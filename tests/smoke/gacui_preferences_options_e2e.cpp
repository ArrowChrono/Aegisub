#include "../../src/app_runtime.h"
#include "../../src/options.h"
#include "../../src/ui/gacui/preferences_options.h"

#include <libaegisub/cajun/writer.h>
#include <libaegisub/fs.h>
#include <libaegisub/exception.h>
#include <libaegisub/json.h>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef GetMessage

#include <filesystem>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <initializer_list>
#include <cstdint>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace {
namespace fs = std::filesystem;
using namespace aegisub::gacui;

void Require(bool value, char const *message) {
	if (!value)
		throw std::runtime_error(message);
}

json::UnknownElement Read(fs::path const& path) {
	std::ifstream stream(path, std::ios::binary);
	Require(stream.good(), "Configuration artifact cannot be read");
	return agi::json_util::parse(stream);
}

template <typename T>
void Write(fs::path const& path, T const& value) {
	std::ofstream stream(path, std::ios::binary);
	Require(stream.good(), "Configuration artifact cannot be written");
	agi::JsonWriter::Write(value, stream);
	Require(stream.good(), "Configuration artifact write failed");
}

std::string Canonical(json::UnknownElement const& value) {
	std::ostringstream stream;
	agi::JsonWriter::Write(value, stream);
	return stream.str();
}

constexpr std::array grid_color_phases{
	"GridColorFreshDefaults", "GridColorLegacySeed", "GridColorLegacyMigration", "GridColorLegacyReopen",
	"GridColorExplicitLegacyReopen", "GridColorLegacyResetReopen", "GridColorCustomSeed",
	"GridColorCustomPreserved", "GridColorCustomReopenAndReset", "GridColorCustomResetReopen"};
constexpr std::array grid_color_keys{
	"Standard", "Background/Background", "Selection", "Background/Selection", "Collision", "Background/Inframe",
	"Background/Comment", "Background/Selected Comment", "Header", "Left Column", "Active Border", "Lines", "CPS Error"};
using GridPalette = std::array<agi::Color, 13>;
GridPalette const legacy_grid_palette{
	agi::Color(0, 0, 0), agi::Color(255, 255, 255), agi::Color(0, 0, 0), agi::Color(206, 255, 231), agi::Color(255, 0, 0),
	agi::Color(255, 253, 234), agi::Color(216, 222, 245), agi::Color(211, 238, 238), agi::Color(165, 207, 231),
	agi::Color(196, 236, 201), agi::Color(255, 91, 239), agi::Color(190, 190, 190), agi::Color(255, 0, 0)};
GridPalette const dark_grid_palette{
	agi::Color(241, 241, 241), agi::Color(37, 37, 38), agi::Color(241, 241, 241), agi::Color(37, 79, 120), agi::Color(255, 173, 173),
	agi::Color(91, 140, 101), agi::Color(50, 50, 62), agi::Color(69, 64, 95), agi::Color(45, 45, 48),
	agi::Color(45, 45, 48), agi::Color(105, 183, 240), agi::Color(67, 67, 70), agi::Color(255, 107, 107)};

void GridPaletteState(GridPalette const& expected, bool defaults, bool initialized) {
	Require(ReadPreferencesOptions().grid_colors == expected, "Grid palette projection differs from independent RGB literals");
	for (std::size_t index = 0; index < grid_color_keys.size(); ++index) {
		auto const *option = OPT_GET(std::string("Colour/Subtitle Grid/") + grid_color_keys[index]);
		Require(option->GetColor() == expected[index], "Actual grid palette differs from independent RGB literals");
		Require(option->IsDefault() == defaults, "Grid palette default identity differs from the active host defaults");
	}
	Require(OPT_GET("App/GacUI Grid Colors Initialized")->GetBool() == initialized, "Grid palette migration marker differs from its lifecycle");
}

void ExpectedGridPalette(json::UnknownElement& tree, GridPalette const& palette, bool initialized) {
	auto& root = static_cast<json::Object&>(tree);
	auto& grid = static_cast<json::Object&>(static_cast<json::Object&>(root["Colour"])["Subtitle Grid"]);
	for (std::size_t index = 0; index < grid_color_keys.size(); ++index) {
		std::string const key = grid_color_keys[index];
		auto const slash = key.find('/');
		if (slash == std::string::npos)
			grid[key] = palette[index].GetRgbFormatted();
		else
			static_cast<json::Object&>(grid[key.substr(0, slash)])[key.substr(slash + 1)] = palette[index].GetRgbFormatted();
	}
	static_cast<json::Object&>(root["App"])["GacUI Grid Colors Initialized"] = initialized;
}

using EditorPalette = std::array<agi::Color, 15>;
EditorPalette const dark_editor_palette{
	agi::Color(30, 30, 30), agi::Color(220, 220, 220), agi::Color(106, 153, 85), agi::Color(220, 220, 170), agi::Color(181, 206, 168),
	agi::Color(156, 220, 254), agi::Color(255, 210, 111), agi::Color(212, 212, 212), agi::Color(86, 156, 214), agi::Color(206, 145, 120),
	agi::Color(255, 108, 108), agi::Color(100, 35, 35), agi::Color(197, 134, 192), agi::Color(78, 201, 176), agi::Color(220, 220, 170)};

void ExpectedEditorPalette(json::UnknownElement& tree, EditorPalette const& palette);

void ExpectedAudioRestore(json::UnknownElement& tree) {
	auto& root = static_cast<json::Object&>(tree);
	auto& colour = static_cast<json::Object&>(root["Colour"]);
	auto& audio = static_cast<json::Object&>(colour["Audio Display"]);
	audio["Play Cursor"] = agi::Color(255, 255, 255).GetRgbFormatted();
	audio["Line boundary Start"] = agi::Color(255, 127, 120).GetRgbFormatted();
	audio["Line boundary End"] = agi::Color(110, 173, 255).GetRgbFormatted();
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	auto& audio_options = static_cast<json::Object&>(root["Audio"]);
	auto& display = static_cast<json::Object&>(audio_options["Display"]);
	static_cast<json::Object&>(display["Skia"])["Enabled"] = true;
#endif
}

void GridColorPhase(fs::path const& artifacts, fs::path const& config, std::string const& phase) {
	auto custom = legacy_grid_palette;
	custom[4] = agi::Color(12, 34, 56);
	bool const custom_profile = phase.starts_with("GridColorCustom");
	auto const seed_artifact = artifacts / (custom_profile ? "grid-custom-seed-config.json" : "grid-legacy-seed-config.json");
	if (phase.ends_with("Seed")) {
		GridPaletteState(legacy_grid_palette, true, false);
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		if (custom_profile)
			OPT_SET("Colour/Subtitle Grid/Collision")->SetColor(custom[4]);
		config::opt->Flush();
		Write(seed_artifact, Read(config));
	}
	else if (phase == "GridColorFreshDefaults") {
		GridPaletteState(dark_grid_palette, true, true);
		config::opt->Flush();
		auto const persisted = Canonical(Read(config));
		InitializeGridColorDefaults();
		GridPaletteState(dark_grid_palette, true, true);
		config::opt->Flush();
		Require(Canonical(Read(config)) == persisted, "Repeated host initialization changed an already initialized profile");
	}
	else {
		bool const explicit_legacy = phase == "GridColorExplicitLegacyReopen";
		bool const preserved_custom = phase == "GridColorCustomPreserved" || phase == "GridColorCustomReopenAndReset";
		auto const& expected = explicit_legacy ? legacy_grid_palette : preserved_custom ? custom
																						: dark_grid_palette;
		GridPaletteState(expected, !explicit_legacy && !preserved_custom, true);
		config::opt->Flush();
		auto expected_tree = Read(seed_artifact);
		ExpectedGridPalette(expected_tree, expected, true);
		if (phase == "GridColorLegacyResetReopen" || phase == "GridColorCustomResetReopen") {
			ExpectedEditorPalette(expected_tree, dark_editor_palette);
			ExpectedAudioRestore(expected_tree);
		}
		Require(Canonical(Read(config)) == Canonical(expected_tree), "Palette initialization or restart changed unrelated persisted options");
		if (phase == "GridColorLegacyReopen") {
			auto pending = ReadPreferencesOptions();
			pending.grid_colors = legacy_grid_palette;
			WritePreferencesOptions(pending);
			GridPaletteState(legacy_grid_palette, false, true);
		}
		else if (explicit_legacy || phase == "GridColorCustomReopenAndReset") {
			ResetPreferencesOptions();
			GridPaletteState(dark_grid_palette, true, true);
			ExpectedGridPalette(expected_tree, dark_grid_palette, true);
			ExpectedEditorPalette(expected_tree, dark_editor_palette);
			ExpectedAudioRestore(expected_tree);
			Require(Canonical(Read(config)) == Canonical(expected_tree), "Restoring dark defaults changed unrelated persisted options");
		}
	}
	Write(artifacts / (phase + "-config.json"), Read(config));
}

constexpr std::array editor_color_phases{
	"EditorColorFreshDefaults", "EditorColorLegacySeed", "EditorColorLegacyPreserved", "EditorColorCustomSeed",
	"EditorColorCustomPreserved",
	"EditorColorRestoreApplyAndReopen", "EditorColorRestoredReopen", "EditorColorUnrelatedOptionsUnchanged"};
constexpr std::array editor_color_keys{
	"Colour/Subtitle/Background", "Colour/Subtitle/Syntax/Normal", "Colour/Subtitle/Syntax/Comment",
	"Colour/Subtitle/Syntax/Drawing Command", "Colour/Subtitle/Syntax/Drawing X", "Colour/Subtitle/Syntax/Drawing Y",
	"Colour/Subtitle/Syntax/Brackets", "Colour/Subtitle/Syntax/Slashes", "Colour/Subtitle/Syntax/Tags",
	"Colour/Subtitle/Syntax/Parameters", "Colour/Subtitle/Syntax/Error", "Colour/Subtitle/Syntax/Background/Error",
	"Colour/Subtitle/Syntax/Line Break", "Colour/Subtitle/Syntax/Karaoke Template", "Colour/Subtitle/Syntax/Karaoke Variable"};
EditorPalette const legacy_editor_palette{
	agi::Color(255, 255, 255), agi::Color(0, 0, 0), agi::Color(0, 0, 0), agi::Color(0, 0, 0), agi::Color(40, 130, 200),
	agi::Color(40, 130, 70), agi::Color(20, 50, 255), agi::Color(255, 0, 200), agi::Color(90, 90, 90), agi::Color(40, 90, 40),
	agi::Color(200, 0, 0), agi::Color(255, 200, 200), agi::Color(160, 160, 160), agi::Color(128, 0, 192), agi::Color(128, 0, 192)};
EditorPalette CustomEditorPalette() {
	auto palette = dark_editor_palette;
	palette[0] = agi::Color(244, 238, 225);
	palette[8] = agi::Color(17, 34, 51);
	palette[11] = agi::Color(120, 50, 75);
	return palette;
}

void EditorPaletteState(EditorPalette const& expected) {
	Require(ReadPreferencesOptions().editor_colors == expected, "Editor palette projection differs from independent RGB literals");
	Require(EditorColorKeys().size() == editor_color_keys.size(), "Editor color key inventory has changed");
	for (std::size_t index = 0; index < editor_color_keys.size(); ++index) {
		Require(std::string(EditorColorKeys()[index]) == editor_color_keys[index], "Editor color key order differs from the independent complete inventory");
		auto const *option = OPT_GET(editor_color_keys[index]);
		Require(option->GetColor() == expected[index], "Actual editor color differs from independent RGB literals");
		Require(option->IsDefault() == (expected[index] == dark_editor_palette[index]), "Editor color default identity differs from the active Gac host default");
	}
}

void ExpectedEditorPalette(json::UnknownElement& tree, EditorPalette const& palette) {
	auto& subtitle = static_cast<json::Object&>(static_cast<json::Object&>(tree)["Colour"])["Subtitle"];
	static_cast<json::Object&>(subtitle)["Background"] = palette[0].GetRgbFormatted();
	auto& syntax = static_cast<json::Object&>(static_cast<json::Object&>(subtitle)["Syntax"]);
	std::string const prefix = "Colour/Subtitle/Syntax/";
	for (std::size_t index = 1; index < editor_color_keys.size(); ++index) {
		auto const key = std::string(editor_color_keys[index]).substr(prefix.size());
		if (key == "Background/Error")
			static_cast<json::Object&>(syntax["Background"])["Error"] = palette[index].GetRgbFormatted();
		else
			syntax[key] = palette[index].GetRgbFormatted();
	}
}

void SeedEditorProfile(fs::path const& config, bool custom) {
	json::UnknownElement seed = json::Object{};
	if (custom) {
		auto const palette = CustomEditorPalette();
		auto& subtitle = static_cast<json::Object&>(static_cast<json::Object&>(seed)["Colour"])["Subtitle"];
		static_cast<json::Object&>(subtitle)["Background"] = palette[0].GetRgbFormatted();
		auto& syntax = static_cast<json::Object&>(static_cast<json::Object&>(subtitle)["Syntax"]);
		syntax["Tags"] = palette[8].GetRgbFormatted();
		static_cast<json::Object&>(syntax["Background"])["Error"] = palette[11].GetRgbFormatted();
	}
	else
		ExpectedEditorPalette(seed, legacy_editor_palette);
	auto& root = static_cast<json::Object&>(seed);
	static_cast<json::Object&>(root["App"])["GacUI Grid Colors Initialized"] = true;
	auto& colour = static_cast<json::Object&>(root["Colour"]);
	auto& subtitle = static_cast<json::Object&>(colour["Subtitle"]);
	subtitle["Character Marker"] = agi::Color(90, 120, 180).GetRgbFormatted();
	subtitle["Character Marker Error"] = agi::Color(210, 60, 60).GetRgbFormatted();
	static_cast<json::Object&>(static_cast<json::Object&>(subtitle["Syntax"])["Bold"])["Comment"] = false;
	auto& audio = static_cast<json::Object&>(colour["Audio Display"]);
	audio["Play Cursor"] = agi::Color(90, 80, 70).GetRgbFormatted();
	audio["Line boundary Start"] = agi::Color(216, 0, 0).GetRgbFormatted();
	audio["Line boundary End"] = (custom ? agi::Color(19, 41, 237) : agi::Color(0, 0, 216)).GetRgbFormatted();
	static_cast<json::Object&>(static_cast<json::Object&>(colour["Style Editor"])["Background"])["Preview"] =
		(custom ? agi::Color(137, 65, 190) : agi::Color(125, 153, 176)).GetRgbFormatted();
	auto& grid = static_cast<json::Object&>(colour["Subtitle Grid"]);
	grid["Collision"] = agi::Color(12, 34, 56).GetRgbFormatted();
	auto& subtitle_options = static_cast<json::Object&>(root["Subtitle"]);
	auto& edit_box = static_cast<json::Object&>(subtitle_options["Edit Box"]);
	static_cast<json::Object&>(static_cast<json::Object&>(edit_box["Character Markers"])["Show"])["Line Endings"] = true;
	Write(config, seed);
}

void EditorColorPhase(fs::path const& artifacts, fs::path const& config, std::string const& phase) {
	if (phase == "EditorColorFreshDefaults") {
		EditorPaletteState(dark_editor_palette);
		Require(OPT_GET("Colour/Audio Display/Line boundary Start")->GetColor() == agi::Color(255, 127, 120) &&
				OPT_GET("Colour/Audio Display/Line boundary End")->GetColor() == agi::Color(110, 173, 255) &&
				OPT_GET("Colour/Style Editor/Background/Preview")->GetColor() == agi::Color(85, 91, 101),
				"Fresh Gac audio boundaries or style-preview background differ from independent dark RGB defaults");
		auto const baseline = ReadPreferencesOptions();
		WritePreferencesOptions(baseline);
		EditorPaletteState(dark_editor_palette);
		Write(artifacts / (phase + "-config.json"), Read(config));
		return;
	}
	bool const legacy = phase == "EditorColorLegacySeed" || phase == "EditorColorLegacyPreserved";
	auto const& original = legacy ? legacy_editor_palette : CustomEditorPalette();
	auto const seed_file = artifacts / (legacy ? "editor-legacy-seed-config.json" : "editor-custom-seed-config.json");
	Require(OPT_GET("Colour/Audio Display/Line boundary Start")->GetColor() == agi::Color(216, 0, 0) &&
			OPT_GET("Colour/Audio Display/Line boundary End")->GetColor() == (legacy ? agi::Color(0, 0, 216) : agi::Color(19, 41, 237)) &&
			OPT_GET("Colour/Style Editor/Background/Preview")->GetColor() == (legacy ? agi::Color(125, 153, 176) : agi::Color(137, 65, 190)),
			"Gac frontend defaults replaced saved legacy or customized audio/style RGB");
	Require(OPT_GET("Colour/Subtitle/Character Marker")->GetColor() == agi::Color(90, 120, 180) &&
				OPT_GET("Colour/Subtitle/Character Marker Error")->GetColor() == agi::Color(210, 60, 60) &&
				OPT_GET("Colour/Audio Display/Play Cursor")->GetColor() == agi::Color(90, 80, 70) &&
				OPT_GET("Colour/Subtitle Grid/Collision")->GetColor() == agi::Color(12, 34, 56) &&
				!OPT_GET("Colour/Subtitle/Syntax/Bold/Comment")->GetBool() &&
				OPT_GET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->GetBool(),
			"Editor palette lifecycle altered independent saved color or non-color sentinels");
	bool const restored = phase == "EditorColorRestoredReopen" || phase == "EditorColorUnrelatedOptionsUnchanged";
	EditorPaletteState(restored ? dark_editor_palette : original);
	config::opt->Flush();
	if (phase.ends_with("Seed"))
		Write(seed_file, Read(config));
	else {
		auto expected = Read(seed_file);
		if (restored)
			ExpectedEditorPalette(expected, dark_editor_palette);
		Require(Canonical(Read(config)) == Canonical(expected), "Fresh process changed the complete saved editor profile");
		if (phase == "EditorColorRestoreApplyAndReopen") {
			auto pending = ReadPreferencesOptions();
			pending.editor_colors = dark_editor_palette;
			WritePreferencesOptions(pending);
			ExpectedEditorPalette(expected, dark_editor_palette);
			EditorPaletteState(dark_editor_palette);
			Require(Canonical(Read(config)) == Canonical(expected), "Editor restore Apply changed options outside the complete editor color inventory");
			Write(artifacts / "editor-restored-config.json", Read(config));
		}
		else if (phase == "EditorColorUnrelatedOptionsUnchanged") {
			auto pending = ReadPreferencesOptions();
			pending.editor_colors = original;
			WritePreferencesOptions(pending);
			EditorPaletteState(original);
			ExpectedEditorPalette(expected, original);
			Require(Canonical(Read(config)) == Canonical(expected), "Changing editor colors modified unrelated saved options");
			ResetPreferencesOptions();
			EditorPaletteState(dark_editor_palette);
			ExpectedEditorPalette(expected, dark_editor_palette);
			ExpectedGridPalette(expected, dark_grid_palette, true);
			auto& colour = static_cast<json::Object&>(static_cast<json::Object&>(expected)["Colour"]);
			ExpectedAudioRestore(expected);
			auto& syntax = static_cast<json::Object&>(static_cast<json::Object&>(colour["Subtitle"])["Syntax"]);
			static_cast<json::Object&>(syntax["Bold"])["Comment"] = true;
			Require(Canonical(Read(config)) == Canonical(expected), "Global Restore omitted editor colors or changed outside its known editable color defaults");
		}
		else {
			WritePreferencesOptions(ReadPreferencesOptions());
			Require(Canonical(Read(config)) == Canonical(expected), "No-op Preferences Apply changed saved editor colors or unrelated options");
		}
	}
	Write(artifacts / (phase + "-config.json"), Read(config));
}

void LiteralState(bool overwrite) {
	Require(ReadPreferencesOptions().time_edit_overwrite == overwrite, "Preferences projection differs from literal policy");
	Require(OPT_GET("Subtitle/Time Edit/Insert Mode")->GetBool() == overwrite, "Actual option differs from literal policy");
	Require(OPT_GET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->GetBool() && !OPT_GET("Audio/Display/Draw/Keyframes in Karaoke Mode")->GetBool(),
			"Read-only character-marker and karaoke sentinels were reset or changed");
}

void LinkedState(std::int64_t policy, bool audio) {
	auto const options = ReadPreferencesOptions();
	Require(options.linked_file_policy == policy && options.video_open_audio == audio, "Preferences linked-media projection differs from literals");
	Require(OPT_GET("App/Auto/Load Linked Files")->GetInt() == policy && OPT_GET("Video/Open Audio")->GetBool() == audio,
			"Actual linked-media options differ from literals");
	LiteralState(true);
}

void ExpectedLinked(json::UnknownElement& tree, std::int64_t policy, bool audio) {
	auto& app = static_cast<json::Object&>(tree)["App"];
	auto& automatic = static_cast<json::Object&>(app)["Auto"];
	static_cast<json::Object&>(automatic)["Load Linked Files"] = policy;
	auto& video = static_cast<json::Object&>(tree)["Video"];
	static_cast<json::Object&>(video)["Open Audio"] = audio;
}

void BackupState(bool enabled, std::string const& path) {
	auto const options = ReadPreferencesOptions();
	Require(options.backup_enabled == enabled && options.backup_path == path,
			"Backup Preferences projection differs from independent literal state");
	Require(OPT_GET("App/Auto/Backup")->GetBool() == enabled && OPT_GET("Path/Auto/Backup")->GetString() == path,
			"Actual backup options differ from independent literal state");
	LiteralState(true);
}

void ExpectedBackup(json::UnknownElement& tree, bool enabled, std::string const& path) {
	auto& app = static_cast<json::Object&>(tree)["App"];
	auto& automatic = static_cast<json::Object&>(app)["Auto"];
	static_cast<json::Object&>(automatic)["Backup"] = enabled;
	auto& paths = static_cast<json::Object&>(tree)["Path"];
	auto& automatic_paths = static_cast<json::Object&>(paths)["Auto"];
	static_cast<json::Object&>(automatic_paths)["Backup"] = path;
}

void EveryChangeState(bool enabled) {
	Require(ReadPreferencesOptions().autosave_on_every_change == enabled &&
				OPT_GET("App/Auto/Save on Every Change")->GetBool() == enabled,
			"Every-change Preferences projection or actual option differs from literal state");
	LiteralState(true);
}
void ExpectedEveryChange(json::UnknownElement& tree, bool enabled) {
	auto& automatic = static_cast<json::Object&>(static_cast<json::Object&>(tree)["App"])["Auto"];
	static_cast<json::Object&>(automatic)["Save on Every Change"] = enabled;
}

void ExternalChangesState(bool enabled) {
	Require(ReadPreferencesOptions().reload_external_changes == enabled &&
				OPT_GET("App/Auto/Reload External Changes")->GetBool() == enabled,
			"External-change Preferences projection or actual option differs from literal state");
	LiteralState(true);
}
void ExpectedExternalChanges(json::UnknownElement& tree, bool enabled) {
	auto& automatic = static_cast<json::Object&>(static_cast<json::Object&>(tree)["App"])["Auto"];
	static_cast<json::Object&>(automatic)["Reload External Changes"] = enabled;
}

void AutosaveState(bool enabled, std::int64_t interval, std::string const& path) {
	auto const options = ReadPreferencesOptions();
	Require(options.autosave_enabled == enabled && options.autosave_interval == interval && options.autosave_path == path,
			"Autosave projection differs from independent literals");
	Require(OPT_GET("App/Auto/Save")->GetBool() == enabled && OPT_GET("App/Auto/Save Every Seconds")->GetInt() == interval &&
				OPT_GET("Path/Auto/Save")->GetString() == path,
			"Persisted autosave options differ from independent literals");
	LiteralState(true);
}
void ExpectedAutosave(json::UnknownElement& tree, bool enabled, std::int64_t interval, std::string const& path) {
	auto& automatic = static_cast<json::Object&>(static_cast<json::Object&>(tree)["App"])["Auto"];
	static_cast<json::Object&>(automatic)["Save"] = enabled;
	static_cast<json::Object&>(automatic)["Save Every Seconds"] = interval;
	auto& paths = static_cast<json::Object&>(static_cast<json::Object&>(tree)["Path"])["Auto"];
	static_cast<json::Object&>(paths)["Save"] = path;
}

constexpr std::array coordinate_font_phases{
	"CoordinateFontApply", "CoordinateFontReopenAndReset", "CoordinateFontRestoredReopen"};

void CoordinateFontState(std::int64_t expected) {
	Require(ReadPreferencesOptions().visual_coordinate_font_size == expected, "Coordinate font draft projection differs from independent literal");
	Require(OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt() == expected, "Coordinate font actual option differs from independent literal");
	Require(OPT_GET("Subtitle/Grid/Skia/Enabled")->GetBool(), "Unrelated unavailable grid renderer preference changed");
}

void CoordinateFontPhase(fs::path const& artifacts, fs::path const& config, std::string const& phase) {
	if (phase == "CoordinateFontApply") {
		Require(ReadPreferencesOptions().visual_coordinate_font_size == 12, "Coordinate font default differs from wx default");
		OPT_SET("Subtitle/Grid/Skia/Enabled")->SetBool(true);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "coordinate-font-baseline-config.json", baseline);
		auto pending = ReadPreferencesOptions();
		pending.visual_coordinate_font_size = 26;
		CoordinateFontState(12);
		Require(Canonical(Read(config)) == Canonical(baseline), "Coordinate font draft changed persisted settings before Apply");
		WritePreferencesOptions(pending);
		CoordinateFontState(26);
		auto& tool = static_cast<json::Object&>(static_cast<json::Object&>(baseline)["Tool"]);
		static_cast<json::Object&>(tool["Visual"])["Coordinate Font Size"] = std::int64_t{26};
		Require(Canonical(Read(config)) == Canonical(baseline), "Coordinate font Apply changed settings outside its editable key");
		Write(artifacts / "coordinate-font-applied-config.json", Read(config));
	}
	else if (phase == "CoordinateFontReopenAndReset") {
		CoordinateFontState(26);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "coordinate-font-applied-config.json")), "Coordinate font fresh process did not retain complete applied settings");
		ResetPreferencesOptions();
		CoordinateFontState(12);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "coordinate-font-baseline-config.json")), "Coordinate font Restore changed unrelated settings");
		Write(artifacts / "coordinate-font-restored-config.json", Read(config));
	}
	else {
		Require(phase == "CoordinateFontRestoredReopen", "Unknown coordinate font process phase");
		CoordinateFontState(12);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "coordinate-font-baseline-config.json")), "Coordinate font fresh process did not retain restored defaults");
	}
}

constexpr std::array visual_nudge_phases{
	"VisualNudgeApply", "VisualNudgeReopenAndReset", "VisualNudgeRestoredReopen"};
constexpr std::array visual_nudge_keys{
	"Rotate Step", "Rotate Step Large", "Scale Step", "Scale Step Large", "Origin Step", "Origin Step Large", "Shear Step", "Shear Step Large"};
constexpr std::array visual_nudge_defaults{1.0, 15.0, 1.0, 10.0, 1.0, 10.0, 0.01, 0.1};
constexpr std::array visual_nudge_custom{0.25, 22.5, 0.75, 12.25, 1.5, 20.75, 0.125, 0.625};

void VisualNudgeState(std::array<double, 8> const& expected) {
	Require(ReadPreferencesOptions().visual_nudge_steps == expected, "Visual Nudge draft projection differs from independent literals");
	for (std::size_t index = 0; index < expected.size(); ++index)
		Require(OPT_GET(std::string("Tool/Visual/Nudge/") + visual_nudge_keys[index])->GetDouble() == expected[index],
				"Visual Nudge actual option differs from independent literals");
	Require(OPT_GET("Subtitle/Grid/Skia/Enabled")->GetBool(),
			"Unrelated unavailable grid renderer preference changed");
}

void VisualNudgePhase(fs::path const& artifacts, fs::path const& config, std::string const& phase) {
	if (phase == "VisualNudgeApply") {
		Require(ReadPreferencesOptions().visual_nudge_steps == visual_nudge_defaults, "Visual Nudge defaults differ from wx defaults");
		OPT_SET("Subtitle/Grid/Skia/Enabled")->SetBool(true);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "visual-nudge-baseline-config.json", baseline);
		auto shear_pending = ReadPreferencesOptions();
		shear_pending.visual_nudge_steps[6] = 0.375;
		shear_pending.visual_nudge_steps[7] = 0.875;
		VisualNudgeState(visual_nudge_defaults);
		WritePreferencesOptions(shear_pending);
		auto shear_expected = Read(artifacts / "visual-nudge-baseline-config.json");
		auto& shear_tool = static_cast<json::Object&>(static_cast<json::Object&>(shear_expected)["Tool"]);
		auto& shear_visual = static_cast<json::Object&>(shear_tool["Visual"]);
		auto& shear_nudge = static_cast<json::Object&>(shear_visual["Nudge"]);
		shear_nudge["Shear Step"] = 0.375;
		shear_nudge["Shear Step Large"] = 0.875;
		Require(Canonical(Read(config)) == Canonical(shear_expected), "Shear Nudge Apply changed settings outside its two keys");
		Write(artifacts / "shear-nudge-two-key-config.json", Read(config));
		shear_pending.visual_nudge_steps = visual_nudge_defaults;
		WritePreferencesOptions(shear_pending);
		Require(Canonical(Read(config)) == Canonical(baseline), "Shear Nudge restoration changed unrelated settings");
		auto pending = ReadPreferencesOptions();
		pending.visual_nudge_steps = visual_nudge_custom;
		VisualNudgeState(visual_nudge_defaults);
		Require(Canonical(Read(config)) == Canonical(baseline), "Visual Nudge draft changed persisted settings before Apply");
		WritePreferencesOptions(pending);
		VisualNudgeState(visual_nudge_custom);
		auto& tool = static_cast<json::Object&>(static_cast<json::Object&>(baseline)["Tool"]);
		auto& visual = static_cast<json::Object&>(tool["Visual"]);
		auto& nudge = static_cast<json::Object&>(visual["Nudge"]);
		for (std::size_t index = 0; index < visual_nudge_keys.size(); ++index)
			nudge[visual_nudge_keys[index]] = visual_nudge_custom[index];
		Require(Canonical(Read(config)) == Canonical(baseline), "Visual Nudge Apply changed settings outside the eight editable keys");
		Write(artifacts / "visual-nudge-applied-config.json", Read(config));
	}
	else if (phase == "VisualNudgeReopenAndReset") {
		VisualNudgeState(visual_nudge_custom);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "visual-nudge-applied-config.json")), "Visual Nudge fresh process did not retain complete applied settings");
		ResetPreferencesOptions();
		VisualNudgeState(visual_nudge_defaults);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "visual-nudge-baseline-config.json")), "Visual Nudge Restore changed unrelated settings");
		Write(artifacts / "visual-nudge-restored-config.json", Read(config));
	}
	else {
		Require(phase == "VisualNudgeRestoredReopen", "Unknown Visual Nudge process phase");
		VisualNudgeState(visual_nudge_defaults);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "visual-nudge-baseline-config.json")), "Visual Nudge fresh process did not retain restored defaults");
	}
}

constexpr std::array perspective_phases{
	"PerspectivePreferencesApply", "PerspectivePreferencesReopenAndReset", "PerspectivePreferencesRestoredReopen"};

void PerspectivePreferencesState(bool custom) {
	auto const state = ReadPreferencesOptions();
	Require(state.visual_perspective_fit_text == !custom &&
				state.visual_perspective_best_fit == custom &&
				state.visual_perspective_fax_frz_only == custom,
			"Perspective policy projection differs from independent expectations");
	Require(state.visual_perspective_decimal_places == (custom ? 6 : 4) &&
				state.visual_perspective_shape_tolerance == (custom ? 0.375 : 0.1) &&
				state.visual_perspective_nudge_steps == (custom ? std::array{2.25, 37.5} : std::array{1.0, 10.0}),
			"Perspective numeric projection differs from independent literals");
	Require(OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool() == !custom &&
				OPT_GET("Tool/Visual/Perspective/Best Fit")->GetBool() == custom &&
				OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool() == custom &&
				OPT_GET("Tool/Visual/Perspective/Decimal Places")->GetInt() == (custom ? 6 : 4) &&
				OPT_GET("Tool/Visual/Perspective/Shape Tolerance")->GetDouble() == (custom ? 0.375 : 0.1) &&
				OPT_GET("Tool/Visual/Nudge/Perspective Step")->GetDouble() == (custom ? 2.25 : 1.0) &&
				OPT_GET("Tool/Visual/Nudge/Perspective Step Large")->GetDouble() == (custom ? 37.5 : 10.0),
			"Perspective actual options differ from independent literals");
}

void PerspectivePreferencesPhase(fs::path const& artifacts, fs::path const& config, std::string const& phase) {
	if (phase == "PerspectivePreferencesApply") {
		PerspectivePreferencesState(false);
		OPT_SET("Subtitle/Grid/Skia/Enabled")->SetBool(true);
		config::opt->Flush();
		auto const baseline = Read(config);
		Write(artifacts / "perspective-preferences-baseline-config.json", baseline);
		auto pending = ReadPreferencesOptions();
		pending.visual_perspective_fit_text = false;
		pending.visual_perspective_best_fit = true;
		pending.visual_perspective_fax_frz_only = true;
		pending.visual_perspective_decimal_places = 6;
		pending.visual_perspective_shape_tolerance = 0.375;
		pending.visual_perspective_nudge_steps = {2.25, 37.5};
		PerspectivePreferencesState(false);
		Require(Canonical(Read(config)) == Canonical(baseline), "Perspective draft persisted before Apply");
		WritePreferencesOptions(pending);
		PerspectivePreferencesState(true);
		auto expected = Read(artifacts / "perspective-preferences-baseline-config.json");
		auto& tool = static_cast<json::Object&>(static_cast<json::Object&>(expected)["Tool"]);
		auto& visual = static_cast<json::Object&>(tool["Visual"]);
		auto& perspective = static_cast<json::Object&>(visual["Perspective"]);
		perspective["Fit Text"] = false;
		perspective["Best Fit"] = true;
		perspective["Fax Frz Only"] = true;
		perspective["Decimal Places"] = int64_t{6};
		perspective["Shape Tolerance"] = 0.375;
		auto& nudge = static_cast<json::Object&>(visual["Nudge"]);
		nudge["Perspective Step"] = 2.25;
		nudge["Perspective Step Large"] = 37.5;
		Require(Canonical(Read(config)) == Canonical(expected), "Perspective Apply changed settings outside its seven keys");
		Write(artifacts / "perspective-preferences-applied-config.json", Read(config));
	}
	else if (phase == "PerspectivePreferencesReopenAndReset") {
		PerspectivePreferencesState(true);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "perspective-preferences-applied-config.json")),
				"Perspective fresh process lost applied or ignored policy values");
		ResetPreferencesOptions();
		PerspectivePreferencesState(false);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "perspective-preferences-baseline-config.json")),
				"Perspective Restore changed unrelated settings");
	}
	else {
		Require(phase == "PerspectivePreferencesRestoredReopen", "Unknown Perspective preferences phase");
		PerspectivePreferencesState(false);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "perspective-preferences-baseline-config.json")),
				"Perspective fresh process did not retain restored defaults");
	}
}

constexpr std::array visual_appearance_phases{
	"VisualAppearanceApply", "VisualAppearanceReopenAndReset", "VisualAppearanceRestoredReopen"};
constexpr std::array visual_color_keys{
	"Lines Primary", "Lines Secondary", "Highlight Primary", "Highlight Secondary", "Perspective Invalid Line", "Perspective Invalid Handle"};
using VisualPalette = std::array<agi::Color, 6>;
VisualPalette const visual_defaults{agi::Color(187, 0, 0), agi::Color(106, 32, 19), agi::Color(255, 169, 40), agi::Color(255, 253, 185), agi::Color(210, 55, 65), agi::Color(235, 80, 85)};
VisualPalette const visual_custom{agi::Color(11, 43, 79), agi::Color(97, 13, 157), agi::Color(37, 181, 61), agi::Color(211, 67, 139), agi::Color(23, 149, 197), agi::Color(173, 227, 41)};

void VisualAppearanceState(bool custom) {
	auto const options = ReadPreferencesOptions();
	auto const& palette = custom ? visual_custom : visual_defaults;
	Require(options.visual_autohide == custom && options.visual_colors == palette && options.visual_shaded_alpha == (custom ? 0.73 : 0.5),
			"Visual appearance draft projection differs from independent literals");
	Require(OPT_GET("Tool/Visual/Autohide")->GetBool() == custom && OPT_GET("Colour/Visual Tools/Shaded Area Alpha")->GetDouble() == (custom ? 0.73 : 0.5),
			"Visual appearance actual flag or alpha differs from independent literals");
	for (std::size_t index = 0; index < palette.size(); ++index)
		Require(OPT_GET(std::string("Colour/Visual Tools/") + visual_color_keys[index])->GetColor() == palette[index], "Visual appearance actual RGB differs from independent literals");
}

void VisualAppearancePhase(fs::path const& artifacts, fs::path const& config, std::string const& phase) {
	if (phase == "VisualAppearanceApply") {
		VisualAppearanceState(false);
		OPT_SET("Subtitle/Grid/Skia/Enabled")->SetBool(true);
		OPT_SET("Tool/Timing Post Processor/Adjacent Bias")->SetDouble(0.375);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "visual-appearance-baseline-config.json", baseline);
		auto pending = ReadPreferencesOptions();
		pending.visual_autohide = true;
		pending.visual_colors = visual_custom;
		pending.visual_shaded_alpha = 0.73;
		VisualAppearanceState(false);
		Require(Canonical(Read(config)) == Canonical(baseline), "Visual appearance draft changed configuration before Apply");
		WritePreferencesOptions(pending);
		VisualAppearanceState(true);
		auto expected = Read(artifacts / "visual-appearance-baseline-config.json");
		auto& tool = static_cast<json::Object&>(static_cast<json::Object&>(expected)["Tool"]);
		static_cast<json::Object&>(tool["Visual"])["Autohide"] = true;
		auto& colors = static_cast<json::Object&>(static_cast<json::Object&>(static_cast<json::Object&>(expected)["Colour"])["Visual Tools"]);
		for (std::size_t index = 0; index < visual_color_keys.size(); ++index)
			colors[visual_color_keys[index]] = visual_custom[index].GetRgbFormatted();
		colors["Shaded Area Alpha"] = 0.73;
		Require(Canonical(Read(config)) == Canonical(expected), "Visual appearance Apply changed configuration outside exactly eight keys");
		Write(artifacts / "visual-appearance-applied-config.json", Read(config));
	}
	else if (phase == "VisualAppearanceReopenAndReset") {
		VisualAppearanceState(true);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "visual-appearance-applied-config.json")), "Visual appearance fresh process lost complete applied configuration");
		ResetPreferencesOptions();
		VisualAppearanceState(false);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "visual-appearance-baseline-config.json")), "Visual appearance Restore changed unrelated options");
		Write(artifacts / "visual-appearance-restored-config.json", Read(config));
	}
	else {
		Require(phase == "VisualAppearanceRestoredReopen", "Unknown visual appearance phase");
		VisualAppearanceState(false);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "visual-appearance-baseline-config.json")), "Visual appearance fresh process lost restored defaults");
	}
}

void Phase(fs::path const& artifacts, std::string const& phase) {
	auto const editor_profile = phase == "EditorColorFreshDefaults" ? "editor-fresh-profile" : phase == "EditorColorLegacySeed" || phase == "EditorColorLegacyPreserved" ? "editor-legacy-profile"
																																										 : "editor-custom-profile";
	auto const profile = phase.starts_with("EditorColor") ? artifacts / editor_profile : artifacts / (phase.starts_with("GridColorCustom") ? "custom-profile" : phase == "GridColorFreshDefaults" ? "fresh-profile"
																																																  : "profile");
	auto const user = profile / "user";
	fs::create_directories(user);
	fs::create_directories(profile / "local");
	auto const config = user / "config.json";
	if (phase == "EditorColorLegacySeed" || phase == "EditorColorCustomSeed") {
		Require(!fs::exists(config), "Editor color seed requires its unique untouched profile");
		SeedEditorProfile(config, phase == "EditorColorCustomSeed");
		Write(artifacts / (phase + "-input-config.json"), Read(config));
	}
	auto const thread = std::this_thread::get_id();
	AppRuntime runtime;
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Headless;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(user);
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks.invoke_main = [thread](agi::dispatch::Thunk const& task) {
		Require(std::this_thread::get_id() == thread, "Unexpected background main dispatch");
		task();
	};
	options.main_queue_hooks.is_main_thread = [thread] { return std::this_thread::get_id() == thread; };
	options.main_queue_hooks.flush_main_jobs = [] { return std::size_t{0}; };
	options.initialize_commands = options.initialize_ui_locale = options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = options.register_export_filters = options.install_png_handler = false;
	if (!phase.starts_with("GridColor") || !phase.ends_with("Seed"))
		options.config_defaults = GacDefaultsConfig();
	std::string error;
	if (!runtime.Initialize(std::move(options), error))
		throw std::runtime_error("Headless AppRuntime initialization failed: " + error);
	Require(runtime.ShellMode() == RuntimeShellMode::Headless, "Unexpected runtime shell");
	if (!phase.starts_with("GridColor") || !phase.ends_with("Seed"))
		InitializeGridColorDefaults();

	if (phase.starts_with("GridColor") || phase.starts_with("EditorColor") || phase.starts_with("VisualNudge") || phase.starts_with("CoordinateFont") || phase.starts_with("PerspectivePreferences") || phase.starts_with("VisualAppearance")) {
		if (phase.starts_with("VisualAppearance"))
			VisualAppearancePhase(artifacts, config, phase);
		else if (phase.starts_with("PerspectivePreferences"))
			PerspectivePreferencesPhase(artifacts, config, phase);
		else if (phase.starts_with("CoordinateFont"))
			CoordinateFontPhase(artifacts, config, phase);
		else if (phase.starts_with("VisualNudge"))
			VisualNudgePhase(artifacts, config, phase);
		else if (phase.starts_with("EditorColor"))
			EditorColorPhase(artifacts, config, phase);
		else
			GridColorPhase(artifacts, config, phase);
		runtime.Shutdown();
		json::Object evidence;
		evidence["status"] = "passed";
		evidence["phase"] = phase;
		evidence["gui_created"] = false;
		Write(artifacts / (phase + "-result.json"), evidence);
		return;
	}
	else if (phase == "dictionary-apply") {
		Require(ReadPreferencesOptions().dictionary_path == "?user/dictionaries", "Dictionary default differs from independent literal");
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		Write(artifacts / "baseline-config.json", Read(config));
		for (std::string const value : {"", "fixtures/dictionaries/字典", "?user/dictionaries next/字典", "?user/dictionaries-next"}) {
			auto pending = ReadPreferencesOptions();
			auto expected = Read(artifacts / "baseline-config.json");
			pending.dictionary_path = value;
			WritePreferencesOptions(pending);
			Require(ReadPreferencesOptions().dictionary_path == value && OPT_GET("Path/Dictionary")->GetString() == value,
					"Dictionary Apply differs from projection and actual option");
			static_cast<json::Object&>(static_cast<json::Object&>(expected)["Path"])["Dictionary"] = value;
			Require(Canonical(Read(config)) == Canonical(expected), "Dictionary Apply changed outside its one existing key");
			LiteralState(true);
		}
		Write(artifacts / "applied-config.json", Read(config));
	}
	else if (phase == "dictionary-reset") {
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process lost applied dictionary configuration");
		Require(ReadPreferencesOptions().dictionary_path == "?user/dictionaries-next" && OPT_GET("Path/Dictionary")->GetString() == "?user/dictionaries-next",
				"Fresh process lost dictionary projection or option");
		ResetPreferencesOptions();
		Require(ReadPreferencesOptions().dictionary_path == "?user/dictionaries" && OPT_GET("Path/Dictionary")->GetString() == "?user/dictionaries",
				"Dictionary Restore did not immediately reset existing option");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Dictionary Restore changed unrelated defaults or sentinels");
		LiteralState(true);
		Write(artifacts / "restored-config.json", Read(config));
	}
	else if (phase == "dictionary-verify") {
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process lost dictionary restored defaults");
		Require(ReadPreferencesOptions().dictionary_path == "?user/dictionaries" && OPT_GET("Path/Dictionary")->GetString() == "?user/dictionaries",
				"Restored dictionary projection or option differs from default literal");
		LiteralState(true);
		Write(artifacts / "final-config.json", Read(config));
	}
	else if (phase == "editor-height-apply") {
		Require(ReadPreferencesOptions().editor_preferred_height == -1, "Editor-height default differs from automatic literal");
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "baseline-config.json", baseline);
		for (std::int64_t value : {-1, 0, 2000, 371}) {
			auto pending = ReadPreferencesOptions();
			auto persisted = Read(config);
			auto expected = Read(artifacts / "baseline-config.json");
			pending.editor_preferred_height = value;
			Require(Canonical(Read(config)) == Canonical(persisted), "Pending editor height persisted before Apply");
			WritePreferencesOptions(pending);
			Require(ReadPreferencesOptions().editor_preferred_height == value && OPT_GET("Subtitle/Edit Box/Display Height")->GetInt() == value,
					"Editor-height Apply differs from the projection and actual existing option");
			static_cast<json::Object&>(static_cast<json::Object&>(static_cast<json::Object&>(expected)["Subtitle"])["Edit Box"])["Display Height"] = value;
			Require(Canonical(Read(config)) == Canonical(expected), "Editor-height Apply changed outside its one existing key");
			LiteralState(true);
		}
		Write(artifacts / "applied-config.json", Read(config));
	}
	else if (phase == "editor-height-reset") {
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process lost editor-height applied configuration");
		Require(ReadPreferencesOptions().editor_preferred_height == 371 && OPT_GET("Subtitle/Edit Box/Display Height")->GetInt() == 371,
				"Fresh process lost editor-height option or projection");
		ResetPreferencesOptions();
		Require(ReadPreferencesOptions().editor_preferred_height == -1 && OPT_GET("Subtitle/Edit Box/Display Height")->GetInt() == -1,
				"Editor-height Restore did not immediately reset the existing option");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Editor-height Restore changed unrelated defaults or sentinels");
		LiteralState(true);
		Write(artifacts / "restored-config.json", Read(config));
	}
	else if (phase == "editor-height-verify") {
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process lost editor-height restored defaults");
		Require(ReadPreferencesOptions().editor_preferred_height == -1 && OPT_GET("Subtitle/Edit Box/Display Height")->GetInt() == -1,
				"Restored editor-height projection or option differs from automatic literal");
		LiteralState(true);
		Write(artifacts / "final-config.json", Read(config));
	}
	else if (phase == "automation-apply") {
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "baseline-config.json", baseline);
		auto pending = ReadPreferencesOptions();
		pending.automation_base_path = "base-a";
		pending.automation_include_path = "include-a|include-b";
		pending.automation_autoload_path = "autoload-a|autoload-b";
		pending.automation_trace_level = 5;
		pending.automation_autoreload_mode = 3;
		Require(Canonical(Read(config)) == Canonical(baseline), "Pending Automation form changed persisted tree");
		WritePreferencesOptions(pending);
		auto expected = Read(artifacts / "baseline-config.json");
		static_cast<json::Object&>(static_cast<json::Object&>(static_cast<json::Object&>(expected)["Path"])["Automation"])["Base"] = "base-a";
		Require(ReadPreferencesOptions().automation_base_path == "base-a", "Applied Automation projection differs from literal");
		static_cast<json::Object&>(static_cast<json::Object&>(static_cast<json::Object&>(expected)["Path"])["Automation"])["Include"] = "include-a|include-b";
		Require(ReadPreferencesOptions().automation_include_path == "include-a|include-b", "Applied Automation projection differs from literal");
		static_cast<json::Object&>(static_cast<json::Object&>(static_cast<json::Object&>(expected)["Path"])["Automation"])["Autoload"] = "autoload-a|autoload-b";
		Require(ReadPreferencesOptions().automation_autoload_path == "autoload-a|autoload-b", "Applied Automation projection differs from literal");
		static_cast<json::Object&>(static_cast<json::Object&>(expected)["Automation"])["Trace Level"] = 5;
		Require(ReadPreferencesOptions().automation_trace_level == 5, "Applied Automation projection differs from literal");
		static_cast<json::Object&>(static_cast<json::Object&>(expected)["Automation"])["Autoreload Mode"] = 3;
		Require(ReadPreferencesOptions().automation_autoreload_mode == 3, "Applied Automation projection differs from literal");
		Require(Canonical(Read(config)) == Canonical(expected), "Automation Apply changed outside exact five keys");
		Write(artifacts / "applied-config.json", Read(config));
	}
	else if (phase == "automation-reset") {
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process lost applied Automation tree");
		ResetPreferencesOptions();
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Automation Restore changed unrelated sentinels");
		Write(artifacts / "restored-config.json", Read(config));
	}
	else if (phase == "automation-verify") {
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process lost restored Automation defaults");
		Require(ReadPreferencesOptions().automation_trace_level == 3 && ReadPreferencesOptions().automation_autoreload_mode == 1, "Automation scalar defaults differ");
	}
	else if (phase == "external-changes-apply") {
		Require(ReadPreferencesOptions().reload_external_changes, "Original external-changes default must be true");
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "baseline-config.json", baseline);
		auto pending = ReadPreferencesOptions();
		pending.reload_external_changes = false;
		ExternalChangesState(true);
		Require(Canonical(Read(config)) == Canonical(baseline), "Pending external-changes form persisted configuration");
		WritePreferencesOptions(pending);
		ExternalChangesState(false);
		ExpectedExternalChanges(baseline, false);
		Require(Canonical(Read(config)) == Canonical(baseline), "Every-change Apply changed outside exactly its existing key");
		Write(artifacts / "applied-config.json", Read(config));
	}
	else if (phase == "external-changes-reset") {
		ExternalChangesState(false);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process lost external-changes Apply tree");
		Write(artifacts / "reopened-config.json", Read(config));
		ResetPreferencesOptions();
		ExternalChangesState(true);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Every-change Restore changed unrelated defaults or sentinels");
		Write(artifacts / "restored-config.json", Read(config));
	}
	else if (phase == "external-changes-verify") {
		ExternalChangesState(true);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process lost restored external-changes true default");
		Write(artifacts / "final-config.json", Read(config));
	}
	else if (phase == "every-change-apply") {
		Require(!ReadPreferencesOptions().autosave_on_every_change, "Original every-change default must be false");
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "baseline-config.json", baseline);
		auto pending = ReadPreferencesOptions();
		pending.autosave_on_every_change = true;
		EveryChangeState(false);
		Require(Canonical(Read(config)) == Canonical(baseline), "Pending every-change form persisted configuration");
		WritePreferencesOptions(pending);
		EveryChangeState(true);
		ExpectedEveryChange(baseline, true);
		Require(Canonical(Read(config)) == Canonical(baseline), "Every-change Apply changed outside exactly its existing key");
		Write(artifacts / "applied-config.json", Read(config));
	}
	else if (phase == "every-change-reset") {
		EveryChangeState(true);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process lost every-change Apply tree");
		Write(artifacts / "reopened-config.json", Read(config));
		ResetPreferencesOptions();
		EveryChangeState(false);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Every-change Restore changed unrelated defaults or sentinels");
		Write(artifacts / "restored-config.json", Read(config));
	}
	else if (phase == "every-change-verify") {
		EveryChangeState(false);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process lost restored every-change false default");
		Write(artifacts / "final-config.json", Read(config));
	}
	else if (phase == "autosave-apply") {
		Require(ReadPreferencesOptions().autosave_enabled && ReadPreferencesOptions().autosave_interval == 60 && ReadPreferencesOptions().autosave_path == "?user/autosave", "Original autosave defaults differ");
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "baseline-config.json", baseline);
		for (auto const& path : {std::string{"?user/recovery/nested"}, std::string{}, std::string{"?script/recovery"}, std::string{"invalid-directory-is-retained"}}) {
			auto const before = Read(config);
			auto const live = ReadPreferencesOptions();
			auto pending = live;
			pending.autosave_enabled = false;
			pending.autosave_interval = 2147483;
			pending.autosave_path = path;
			AutosaveState(live.autosave_enabled, live.autosave_interval, live.autosave_path);
			Require(Canonical(Read(config)) == Canonical(before), "Pending autosave form persisted configuration");
			WritePreferencesOptions(pending);
			AutosaveState(false, 2147483, path);
			ExpectedAutosave(baseline, false, 2147483, path);
			Require(Canonical(Read(config)) == Canonical(baseline), "Autosave Apply changed outside exactly three existing keys");
		}
		Write(artifacts / "applied-config.json", Read(config));
	}
	else if (phase == "autosave-reset") {
		AutosaveState(false, 2147483, "invalid-directory-is-retained");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process lost autosave Apply tree");
		Write(artifacts / "reopened-config.json", Read(config));
		ResetPreferencesOptions();
		AutosaveState(true, 60, "?user/autosave");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Autosave Restore changed unrelated tree or sentinels");
		Write(artifacts / "restored-config.json", Read(config));
	}
	else if (phase == "autosave-verify") {
		AutosaveState(true, 60, "?user/autosave");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process lost restored autosave defaults");
		Write(artifacts / "final-config.json", Read(config));
	}
	else if (phase == "backup-apply") {
		Require(ReadPreferencesOptions().backup_enabled && ReadPreferencesOptions().backup_path == "?user/autoback",
				"Original backup defaults must remain true and ?user/autoback");
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "baseline-config.json", baseline);
		for (auto const& path : {std::string{"?user/backups/nested"}, std::string{}, std::string{"invalid-directory-is-retained"}}) {
			auto before = Read(config);
			auto const live = ReadPreferencesOptions();
			auto pending = live;
			pending.backup_enabled = false;
			pending.backup_path = path;
			BackupState(live.backup_enabled, live.backup_path);
			Require(Canonical(Read(config)) == Canonical(before), "Pending backup form altered configuration");
			WritePreferencesOptions(pending);
			BackupState(false, path);
			ExpectedBackup(baseline, false, path);
			Require(Canonical(Read(config)) == Canonical(baseline), "Backup Apply changed beyond its two existing keys");
		}
		Write(artifacts / "applied-config.json", Read(config));
	}
	else if (phase == "backup-reset") {
		BackupState(false, "invalid-directory-is-retained");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process altered persisted backup tree");
		Write(artifacts / "reopened-config.json", Read(config));
		ResetPreferencesOptions();
		BackupState(true, "?user/autoback");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Backup Restore changed unrelated defaults or sentinels");
		Write(artifacts / "restored-config.json", Read(config));
	}
	else if (phase == "backup-verify") {
		BackupState(true, "?user/autoback");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process lost restored backup defaults or sentinels");
		Write(artifacts / "final-config.json", Read(config));
	}
	else if (phase == "linked-apply") {
		Require(ReadPreferencesOptions().linked_file_policy == 2 && ReadPreferencesOptions().video_open_audio, "Linked-media defaults must be Ask and true");
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		Write(artifacts / "baseline-config.json", Read(config));
		OPT_SET("App/Auto/Load Linked Files")->SetInt(9);
		config::opt->Flush();
		auto legacy = Read(config);
		Write(artifacts / "legacy-config.json", legacy);
		auto pending = ReadPreferencesOptions();
		Require(pending.linked_file_policy == 9, "Invalid legacy policy was silently normalized on read");
		pending.video_open_audio = false;
		LinkedState(9, true);
		Require(Canonical(Read(config)) == Canonical(legacy), "Pending linked-media draft changed actual configuration");
		WritePreferencesOptions(pending);
		LinkedState(9, false);
		ExpectedLinked(legacy, 9, false);
		Require(Canonical(Read(config)) == Canonical(legacy), "Writing another key normalized legacy policy or changed unrelated options");
		Write(artifacts / "legacy-audio-config.json", Read(config));
		for (auto const policy : {1, 2, 0}) {
			pending = ReadPreferencesOptions();
			pending.linked_file_policy = policy;
			pending.video_open_audio = policy == 2;
			WritePreferencesOptions(pending);
			LinkedState(policy, policy == 2);
			auto expected = Read(artifacts / "baseline-config.json");
			ExpectedLinked(expected, policy, policy == 2);
			Require(Canonical(Read(config)) == Canonical(expected), "Never/Always/Ask roundtrip changed more than the two linked-media keys");
			Write(artifacts / ("policy-" + std::to_string(policy) + "-config.json"), Read(config));
		}
		Write(artifacts / "applied-config.json", Read(config));
	}
	else if (phase == "linked-reset") {
		LinkedState(0, false);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process did not retain Never/false complete configuration");
		Write(artifacts / "reopened-config.json", Read(config));
		ResetPreferencesOptions();
		LinkedState(2, true);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Linked-media Restore changed unrelated defaults or sentinels");
		Write(artifacts / "restored-config.json", Read(config));
	}
	else if (phase == "linked-verify") {
		LinkedState(2, true);
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process did not retain Ask/true defaults and sentinels");
		Write(artifacts / "final-config.json", Read(config));
	}
	else if (phase == "apply") {
		Require(ReadPreferencesOptions().time_edit_overwrite, "Existing default must be true");
		Require(!ReadPreferencesOptions().color_swatches_click_to_edit, "Colour swatch click-to-edit default must remain disabled");
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->SetBool(true);
		OPT_SET("Audio/Display/Draw/Keyframes in Karaoke Mode")->SetBool(false);
		config::opt->Flush();
		auto baseline = Read(config);
		Write(artifacts / "baseline-config.json", baseline);
		auto pending = ReadPreferencesOptions();
		pending.time_edit_overwrite = false;
		LiteralState(true);
		Require(Canonical(Read(config)) == Canonical(baseline), "Staging altered real persistent configuration");
		WritePreferencesOptions(pending);
		LiteralState(false);
		auto applied = Read(config);
		auto& subtitle = static_cast<json::Object&>(baseline)["Subtitle"];
		auto& time_edit = static_cast<json::Object&>(subtitle)["Time Edit"];
		static_cast<json::Object&>(time_edit)["Insert Mode"] = false;
		Require(Canonical(applied) == Canonical(baseline), "Apply changed configuration beyond the one existing key");
		// The secondary subtitles provider option follows the same Apply contract:
		// empty follows the main provider, an explicit registered name round-trips
		// through exactly its own existing key, and clearing restores the follow.
		Require(ReadPreferencesOptions().secondary_subtitle_provider.empty() &&
					OPT_GET("Video/Secondary Subtitles/Provider")->GetString().empty(),
				"Secondary subtitles provider default must be empty so it follows the main provider");
		pending = ReadPreferencesOptions();
		pending.secondary_subtitle_provider = "libass";
		Require(Canonical(Read(config)) == Canonical(applied), "Secondary subtitles provider draft changed actual configuration");
		WritePreferencesOptions(pending);
		Require(ReadPreferencesOptions().secondary_subtitle_provider == "libass" &&
					OPT_GET("Video/Secondary Subtitles/Provider")->GetString() == "libass",
				"Secondary subtitles provider Apply differs from the projection and the actual option");
		static_cast<json::Object&>(static_cast<json::Object&>(static_cast<json::Object&>(baseline)["Video"])["Secondary Subtitles"])["Provider"] = "libass";
		Require(Canonical(Read(config)) == Canonical(baseline), "Secondary subtitles provider Apply changed configuration beyond its one existing key");
		pending = ReadPreferencesOptions();
		pending.secondary_subtitle_provider = "";
		WritePreferencesOptions(pending);
		Require(ReadPreferencesOptions().secondary_subtitle_provider.empty() &&
					OPT_GET("Video/Secondary Subtitles/Provider")->GetString().empty(),
				"Clearing the secondary subtitles provider did not restore following the main provider");
		static_cast<json::Object&>(static_cast<json::Object&>(static_cast<json::Object&>(baseline)["Video"])["Secondary Subtitles"])["Provider"] = "";
		Require(Canonical(Read(config)) == Canonical(baseline), "Clearing the secondary subtitles provider changed configuration beyond its one existing key");
		pending = ReadPreferencesOptions();
		pending.color_swatches_click_to_edit = true;
		Require(!OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool() && Canonical(Read(config)) == Canonical(baseline), "Pending colour click preference changed the live or persistent option");
		WritePreferencesOptions(pending);
		Require(ReadPreferencesOptions().color_swatches_click_to_edit && OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool(), "Colour click Apply did not update the typed projection and existing option");
		static_cast<json::Object&>(static_cast<json::Object&>(static_cast<json::Object&>(baseline)["Subtitle"])["Highlight"])["Color Swatches Click to Edit"] = true;
		Require(Canonical(Read(config)) == Canonical(baseline), "Colour click Apply changed configuration beyond its one existing key");
		applied = Read(config);
		Write(artifacts / "applied-config.json", applied);
	}
	else if (phase == "reset") {
		LiteralState(false);
		Require(ReadPreferencesOptions().color_swatches_click_to_edit && OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool(), "Fresh process lost the applied colour click preference");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "applied-config.json")), "Fresh process changed the persisted applied tree");
		Write(artifacts / "reopened-config.json", Read(config));
		ResetPreferencesOptions();
		LiteralState(true);
		Require(!ReadPreferencesOptions().color_swatches_click_to_edit && !OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool(), "Restore did not reset the colour click preference to disabled");
		auto restored = Read(config);
		Require(Canonical(restored) == Canonical(Read(artifacts / "baseline-config.json")), "Restore changed defaults or unrelated sentinels in the complete tree");
		Write(artifacts / "restored-config.json", restored);
	}
	else {
		Require(phase == "verify", "Unknown process phase");
		LiteralState(true);
		Require(!ReadPreferencesOptions().color_swatches_click_to_edit && !OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool(), "Fresh process lost the restored disabled colour click preference");
		Require(Canonical(Read(config)) == Canonical(Read(artifacts / "baseline-config.json")), "Fresh process did not retain restored defaults and sentinels");
		Write(artifacts / "final-config.json", Read(config));
	}
	runtime.Shutdown();
	json::Object evidence;
	evidence["status"] = "passed";
	evidence["phase"] = phase;
	evidence["overwrite"] = phase != "apply";
	if (phase.starts_with("linked-")) {
		evidence["linked_file_policy"] = int64_t{phase == "linked-apply" ? 0 : 2};
		evidence["video_open_audio"] = phase != "linked-apply";
	}
	if (phase.starts_with("backup-")) {
		evidence["backup_enabled"] = phase != "backup-apply";
		evidence["backup_path"] = phase == "backup-apply" ? "invalid-directory-is-retained" : "?user/autoback";
	}
	if (phase.starts_with("every-change-"))
		evidence["autosave_on_every_change"] = phase == "every-change-apply";
	if (phase.starts_with("external-changes-"))
		evidence["reload_external_changes"] = phase != "external-changes-apply";
	evidence["readonly_show_line_endings"] = true;
	evidence["readonly_karaoke_keyframes"] = false;
	evidence["gui_created"] = false;
	Write(artifacts / (phase + "-result.json"), evidence);
}

void Child(fs::path const& artifacts, std::string const& phase, DWORD timeout_ms = 30000) {
	std::wstring executable(32768, L'\0');
	auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
	Require(length > 0 && length < executable.size(), "Executable identity lookup failed");
	executable.resize(length);
	auto command = L"\"" + executable + L"\" \"" + artifacts.wstring() + L"\" --phase " + fs::path(phase).wstring();
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process{};
	if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
		throw std::runtime_error("Starting headless verification process failed; Win32 error " + std::to_string(GetLastError()));
	CloseHandle(process.hThread);
	auto const wait = WaitForSingleObject(process.hProcess, timeout_ms);
	auto const wait_error = wait == WAIT_FAILED ? GetLastError() : DWORD{0};
	DWORD termination_wait = WAIT_OBJECT_0;
	BOOL terminated = FALSE;
	if (wait != WAIT_OBJECT_0) {
		terminated = TerminateProcess(process.hProcess, 1);
		termination_wait = WaitForSingleObject(process.hProcess, 3000);
	}
	DWORD code = 1;
	auto const queried = GetExitCodeProcess(process.hProcess, &code);
	CloseHandle(process.hProcess);
	json::Object exit;
	exit["phase"] = phase;
	exit["timeout_milliseconds"] = int64_t{timeout_ms};
	exit["wait_result"] = int64_t{wait};
	exit["wait_error"] = int64_t{wait_error};
	exit["timed_out"] = wait == WAIT_TIMEOUT;
	exit["exit_code_queried"] = queried != FALSE;
	exit["exit_code"] = int64_t{code};
	exit["termination_attempted"] = wait != WAIT_OBJECT_0;
	exit["terminated"] = terminated != FALSE;
	exit["termination_wait"] = int64_t{termination_wait};
	Write(artifacts / (phase + "-exit.json"), exit);
	Require(wait == WAIT_OBJECT_0, "Headless verification process exceeded its finite deadline or wait failed");
	Require(queried && code == 0, "Headless verification process failed");
}
}

int main(int argc, char **argv) {
	if (argc != 2 && argc != 3 && argc != 4) {
		std::cerr << "Usage: gacui-preferences-options-e2e <artifact-root> [--coordinate-font | --visual-nudge | --perspective | --visual-appearance | --editor-colors | --grid-colors | --dictionary | --editor-height | --linked-media | --backup | --autosave | --autosave-every-change | --external-changes | --phase phase-name]\n";
		return 2;
	}
	fs::path artifacts;
	std::string phase = "supervisor";
	auto failure = [&](std::string const& detail) {
		std::cerr << "Headless Preferences E2E failed (" << phase << "): " << detail << '\n';
		if (!artifacts.empty()) {
			json::Object result;
			result["status"] = "failed";
			result["phase"] = phase;
			result["detail"] = detail;
			if (argc != 4 && fs::exists(artifacts / (phase + "-exit.json")))
				result["child_exit"] = Read(artifacts / (phase + "-exit.json"));
			if (argc != 4 && fs::exists(artifacts / (phase + "-result.json")))
				result["child_result"] = Read(artifacts / (phase + "-result.json"));
			Write(artifacts / (argc == 4 ? phase + "-result.json" : "result.json"), result);
		}
	};
	try {
		artifacts = fs::absolute(agi::fs::PathFromString(argv[1]));
		if (argc == 4) {
			Require(std::string(argv[2]) == "--phase", "Invalid process arguments");
			std::string const requested = argv[3];
			Require(std::ranges::find(visual_appearance_phases, requested) != visual_appearance_phases.end() || std::ranges::find(perspective_phases, requested) != perspective_phases.end() || std::ranges::find(coordinate_font_phases, requested) != coordinate_font_phases.end() || std::ranges::find(visual_nudge_phases, requested) != visual_nudge_phases.end() || std::ranges::find(editor_color_phases, requested) != editor_color_phases.end() || std::ranges::find(grid_color_phases, requested) != grid_color_phases.end() || requested == "dictionary-apply" || requested == "dictionary-reset" || requested == "dictionary-verify" || requested == "editor-height-apply" || requested == "editor-height-reset" || requested == "editor-height-verify" || requested == "automation-apply" || requested == "automation-reset" || requested == "automation-verify" || requested == "apply" || requested == "reset" || requested == "verify" || requested == "linked-apply" || requested == "linked-reset" || requested == "linked-verify" || requested == "backup-apply" || requested == "backup-reset" || requested == "backup-verify" || requested == "autosave-apply" || requested == "autosave-reset" || requested == "autosave-verify" || requested == "every-change-apply" || requested == "every-change-reset" || requested == "every-change-verify" || requested == "external-changes-apply" || requested == "external-changes-reset" || requested == "external-changes-verify", "Invalid process phase");
			phase = requested;
			Phase(artifacts, phase);
		}
		else {
			bool const coordinate_font = argc == 3 && std::string(argv[2]) == "--coordinate-font";
			bool const visual_nudge = argc == 3 && std::string(argv[2]) == "--visual-nudge";
			bool const perspective = argc == 3 && std::string(argv[2]) == "--perspective";
			bool const visual_appearance = argc == 3 && std::string(argv[2]) == "--visual-appearance";
			bool const editor_colors = argc == 3 && std::string(argv[2]) == "--editor-colors";
			bool const grid_colors = argc == 3 && std::string(argv[2]) == "--grid-colors";
			bool const automation = argc == 3 && std::string(argv[2]) == "--automation";
			bool const external_changes = argc == 3 && std::string(argv[2]) == "--external-changes";
			bool const every_change = argc == 3 && std::string(argv[2]) == "--autosave-every-change";
			bool const autosave = argc == 3 && std::string(argv[2]) == "--autosave";
			bool const backup = argc == 3 && std::string(argv[2]) == "--backup";
			bool const dictionary = argc == 3 && std::string(argv[2]) == "--dictionary";
			bool const editor_height = argc == 3 && std::string(argv[2]) == "--editor-height";
			bool const linked = argc == 3 && std::string(argv[2]) == "--linked-media";
			Require(argc == 2 || coordinate_font || visual_nudge || perspective || visual_appearance || editor_colors || grid_colors || dictionary || editor_height || linked || backup || autosave || every_change || external_changes || automation, "Invalid parent scenario argument");
			auto const root = artifacts;
			fs::create_directories(root);
			auto const ticks = std::chrono::system_clock::now().time_since_epoch().count();
			auto const name = "preferences-options-" + std::to_string(ticks) + "-" + std::to_string(GetCurrentProcessId());
			auto const run = root / name;
			Require(fs::create_directory(run), "Unique process artifact directory already exists");
			artifacts = run;
			json::Object latest;
			latest["run_directory"] = name;
			Write(root / "latest-run.json", latest);
			std::cout << "Preferences options artifacts: " << agi::fs::PathToString(artifacts) << '\n';
			if (visual_nudge || coordinate_font || perspective || visual_appearance) {
				auto const& phases = visual_appearance ? visual_appearance_phases : perspective   ? perspective_phases
																				: coordinate_font ? coordinate_font_phases
																								  : visual_nudge_phases;
				std::string const name = visual_appearance ? "Visual appearance" : perspective   ? "Perspective preferences"
																			   : coordinate_font ? "Coordinate font"
																								 : "Visual Nudge";
				auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
				json::Array cases;
				for (auto const *child_phase : phases) {
					phase = child_phase;
					auto const remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
					Require(remaining > 0, (name + " restart workflow exceeded its non-resetting total deadline").c_str());
					Child(artifacts, phase, static_cast<DWORD>(std::min<std::int64_t>(remaining, 30000)));
					auto const child = Read(artifacts / (phase + "-result.json"));
					auto const& child_result = static_cast<json::Object const&>(child);
					Require(static_cast<std::string const&>(child_result.at("status")) == "passed" &&
								static_cast<std::string const&>(child_result.at("phase")) == phase &&
								!static_cast<bool>(child_result.at("gui_created")),
							(name + " process result does not identify its successful headless phase").c_str());
					cases.emplace_back(phase);
				}
				Require(std::chrono::steady_clock::now() < deadline, (name + " restart workflow exceeded its total deadline during result validation").c_str());
				json::Object result;
				result["status"] = "passed";
				result["scenario"] = visual_appearance ? "headless-preferences-visual-appearance-persistence" : perspective   ? "headless-preferences-perspective-persistence"
																											: coordinate_font ? "headless-preferences-coordinate-font-persistence"
																															  : "headless-preferences-visual-nudge-persistence";
				result["case_ids"] = std::move(cases);
				result["fresh_processes"] = static_cast<int64_t>(phases.size());
				result["total_timeout_seconds"] = int64_t{60};
				result["gui_created"] = false;
				result["gui_consumer_acceptance"] = false;
				Write(artifacts / "result.json", result);
				return 0;
			}
			if (editor_colors) {
				auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
				json::Array cases;
				for (auto const *child_phase : editor_color_phases) {
					phase = child_phase;
					auto const remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
					Require(remaining > 0, "Editor color restart workflow exceeded its non-resetting total deadline");
					Child(artifacts, phase, static_cast<DWORD>(std::min<std::int64_t>(remaining, 30000)));
					auto const child = Read(artifacts / (phase + "-result.json"));
					auto const& child_result = static_cast<json::Object const&>(child);
					Require(static_cast<std::string const&>(child_result.at("status")) == "passed" &&
								static_cast<std::string const&>(child_result.at("phase")) == phase &&
								!static_cast<bool>(child_result.at("gui_created")),
							"Editor color process result does not identify its successful headless phase");
					cases.emplace_back(phase);
				}
				Require(std::chrono::steady_clock::now() < deadline, "Editor color restart workflow exceeded its total deadline during result validation");
				json::Object result;
				result["status"] = "passed";
				result["scenario"] = "headless-preferences-editor-color-persistence";
				result["case_ids"] = std::move(cases);
				result["fresh_processes"] = static_cast<int64_t>(editor_color_phases.size());
				result["total_timeout_seconds"] = int64_t{90};
				result["gui_created"] = false;
				result["gui_consumer_acceptance"] = false;
				Write(artifacts / "result.json", result);
				return 0;
			}
			if (grid_colors) {
				json::Array cases;
				for (auto const *child_phase : grid_color_phases) {
					phase = child_phase;
					Child(artifacts, phase);
					auto const child = Read(artifacts / (phase + "-result.json"));
					auto const& child_result = static_cast<json::Object const&>(child);
					Require(static_cast<std::string const&>(child_result.at("status")) == "passed" && static_cast<std::string const&>(child_result.at("phase")) == phase,
							"Grid color process result is missing or does not identify its successful phase");
					cases.emplace_back(phase);
				}
				json::Object result;
				result["status"] = "passed";
				result["scenario"] = "headless-preferences-grid-color-persistence";
				result["case_ids"] = std::move(cases);
				result["fresh_processes"] = static_cast<int64_t>(grid_color_phases.size());
				result["child_timeout_seconds"] = int64_t{30};
				result["gui_consumer_acceptance"] = false;
				Write(artifacts / "result.json", result);
				return 0;
			}
			for (auto const *child_phase : dictionary ? std::initializer_list<char const *>{"dictionary-apply", "dictionary-reset", "dictionary-verify"} : editor_height  ? std::initializer_list<char const *>{"editor-height-apply", "editor-height-reset", "editor-height-verify"}
																																					   : automation       ? std::initializer_list<char const *>{"automation-apply", "automation-reset", "automation-verify"}
																																					   : external_changes ? std::initializer_list<char const *>{"external-changes-apply", "external-changes-reset", "external-changes-verify"}
																																					   : every_change     ? std::initializer_list<char const *>{"every-change-apply", "every-change-reset", "every-change-verify"}
																																					   : autosave         ? std::initializer_list<char const *>{"autosave-apply", "autosave-reset", "autosave-verify"}
																																					   : backup           ? std::initializer_list<char const *>{"backup-apply", "backup-reset", "backup-verify"}
																																					   : linked           ? std::initializer_list<char const *>{"linked-apply", "linked-reset", "linked-verify"}
																																										  : std::initializer_list<char const *>{"apply", "reset", "verify"}) {
				phase = child_phase;
				Child(artifacts, phase);
			}
			json::Object result;
			result["status"] = "passed";
			result["scenario"] = dictionary ? "headless-preferences-dictionary-persistence" : editor_height  ? "headless-preferences-editor-height-persistence"
																						  : automation       ? "headless-preferences-automation-persistence"
																						  : external_changes ? "headless-preferences-external-changes-persistence"
																						  : every_change     ? "headless-preferences-autosave-every-change-persistence"
																						  : autosave         ? "headless-preferences-autosave-persistence"
																						  : backup           ? "headless-preferences-backup-persistence"
																						  : linked           ? "headless-preferences-linked-media-persistence"
																											 : "headless-preferences-time-input-persistence";
			result["fresh_processes"] = int64_t{3};
			result["child_timeout_seconds"] = int64_t{30};
			result["gui_consumer_acceptance"] = false;
			Write(artifacts / "result.json", result);
		}
		return 0;
	}
	catch (agi::Exception const& error) {
		try {
			failure(error.GetMessage());
		}
		catch (agi::Exception const& artifact_error) {
			std::cerr << "Failure artifact error: " << artifact_error.GetMessage() << '\n';
		}
		catch (std::exception const& artifact_error) {
			std::cerr << "Failure artifact error: " << artifact_error.what() << '\n';
		}
		return 1;
	}
	catch (std::exception const& error) {
		try {
			failure(error.what());
		}
		catch (agi::Exception const& artifact_error) {
			std::cerr << "Failure artifact error: " << artifact_error.GetMessage() << '\n';
		}
		catch (std::exception const& artifact_error) {
			std::cerr << "Failure artifact error: " << artifact_error.what() << '\n';
		}
		return 1;
	}
}

void GuiMain() {
	throw std::logic_error("Unexpected graphical bootstrap in headless E2E");
}
