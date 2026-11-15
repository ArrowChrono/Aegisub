#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_io_core.h"
#include "../../src/ass_parse_error.h"
#include "../../src/ass_parser.h"
#include "../../src/ass_style.h"

#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>

namespace {
ProjectProperties SampleProjectProperties() {
	return {
		.automation_scripts = "script.lua",
		.export_filters = "Transform Framerate",
		.export_encoding = "UTF-8",
		.style_storage = "Default",
		.audio_file = "media/audio.wav",
		.video_file = "media/video.mkv",
		.timecodes_file = "media/timecodes.txt",
		.keyframes_file = "media/keyframes.txt",
		.secondary_subtitles_file = "secondary.ass",
		.automation_settings = {{"filter", "enabled"}},
		.video_zoom = 0.75,
		.ar_value = 1.5,
		.scroll_position = 12,
		.active_row = 15,
		.ar_mode = 4,
		.video_position = 123};
}

void ExpectPersistedProjectProperties(ProjectProperties const& properties) {
	EXPECT_EQ("script.lua", properties.automation_scripts);
	EXPECT_EQ("Transform Framerate", properties.export_filters);
	EXPECT_EQ("UTF-8", properties.export_encoding);
	EXPECT_EQ("Default", properties.style_storage);
	EXPECT_EQ("media/audio.wav", properties.audio_file);
	EXPECT_EQ("media/video.mkv", properties.video_file);
	EXPECT_EQ("media/timecodes.txt", properties.timecodes_file);
	EXPECT_EQ("media/keyframes.txt", properties.keyframes_file);
	EXPECT_EQ("secondary.ass", properties.secondary_subtitles_file);
	EXPECT_EQ((std::map<std::string, std::string>{{"filter", "enabled"}}), properties.automation_settings);
	EXPECT_DOUBLE_EQ(0.75, properties.video_zoom);
	EXPECT_DOUBLE_EQ(1.5, properties.ar_value);
	EXPECT_EQ(12, properties.scroll_position);
	EXPECT_EQ(15, properties.active_row);
	EXPECT_EQ(4, properties.ar_mode);
	EXPECT_EQ(123, properties.video_position);
}
}

TEST(ass_project_garbage, copies_and_assigns_project_properties) {
	AssFile original;
	original.Properties = SampleProjectProperties();
	AssFile copy(original);
	AssFile assigned;
	assigned.Properties.video_file = "previous.mkv";
	assigned.Properties.automation_settings["previous"] = "setting";
	assigned = original;

	original.Properties = {};
	ExpectPersistedProjectProperties(copy.Properties);
	ExpectPersistedProjectProperties(assigned.Properties);
	auto const expected_settings = SampleProjectProperties().automation_settings;
	EXPECT_EQ(expected_settings, copy.Properties.automation_settings);
	EXPECT_EQ(expected_settings, assigned.Properties.automation_settings);
}

class ass_project_garbage_snapshot : public testing::TestWithParam<bool> {};

TEST_P(ass_project_garbage_snapshot, save_round_trips_project_properties) {
	AssFile original;
	original.LoadDefault();
	original.Properties = SampleProjectProperties();
	original.Events.front().Text = "saved subtitle";
	if (GetParam()) {
		auto const kept_id = original.AddExtradata("kept", "value");
		original.Events.front().ExtradataIds = std::vector<uint32_t>{kept_id};
		original.AddExtradata("unused", "orphaned");
	}

	AssFile snapshot(original);
	snapshot.CleanExtradata();
	auto const path = agi::fs::UniquePath(
		std::filesystem::temp_directory_path() / "aegisub-project-garbage-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	AssWriteOptions options;
	options.write_project_garbage = true;
	options.write_ui_state = true;
	options.write_extradata = true;
	WriteAssFileForCore(&snapshot, path, agi::vfr::Framerate(), "UTF-8", options);

	AssFile saved;
	ReadAssFileForCore(&saved, path, "UTF-8");
	ExpectPersistedProjectProperties(saved.Properties);
	ASSERT_EQ(1U, saved.Events.size());
	EXPECT_EQ("saved subtitle", saved.Events.front().Text.get());
	if (GetParam()) {
		ASSERT_EQ(1U, saved.Extradata.size());
		EXPECT_EQ("kept", saved.Extradata.front().key);
		EXPECT_EQ("value", saved.Extradata.front().value);
		EXPECT_EQ(std::vector<uint32_t>{saved.Extradata.front().id}, saved.Events.front().ExtradataIds.get());
		ASSERT_EQ(2U, original.Extradata.size());
		EXPECT_EQ("unused", original.Extradata.back().key);
		EXPECT_EQ("orphaned", original.Extradata.back().value);
	}
	else {
		EXPECT_TRUE(saved.Extradata.empty());
	}
	ExpectPersistedProjectProperties(original.Properties);
}

INSTANTIATE_TEST_SUITE_P(with_and_without_extradata, ass_project_garbage_snapshot, testing::Bool());

TEST(ass_project_garbage, parses_literal_automation_settings_from_both_sections) {
	AssFile file;
	AssParser parser(&file, 1);
	parser.AddLine("[Script Info]");
	parser.AddLine("Automation Settings Legacy: old:kept");
	parser.AddLine("Automation Settings Repeat: value:first");
	parser.AddLine("Automation Settings Empty: ");
	parser.AddLine("[Aegisub Project Garbage]");
	parser.AddLine("Automation Settings Repeat: value:second");
	parser.AddLine("Automation Settings  Leading: text:identity");
	parser.AddLine("Automation Settings Unknown#3A#7C#23#2C: text:a#3Ab#7Cc#23d#2Ce|tail:#20");
	parser.AddLine("Automation Settings 字幕: text:雪");
	parser.AddLine("[Script Info]");
	parser.AddLine("Automation Settings Repeat: value:last");

	std::map<std::string, std::string> const expected{
		{" Leading", "text:identity"},
		{"Empty", ""},
		{"Legacy", "old:kept"},
		{"Repeat", "value:last"},
		{"Unknown#3A#7C#23#2C", "text:a#3Ab#7Cc#23d#2Ce|tail:#20"},
		{"字幕", "text:雪"}};
	EXPECT_EQ(expected, file.Properties.automation_settings);
	EXPECT_TRUE(file.Info.empty());
}

TEST(ass_project_garbage, reads_literal_automation_settings_with_existing_line_trimming) {
	auto const path = agi::fs::UniquePath(
		std::filesystem::temp_directory_path() / "aegisub-literal-settings-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	{
		std::ofstream output(path, std::ios::binary);
		ASSERT_TRUE(output.is_open());
		output << "[Script Info]\nScriptType: v4.00+\n"
			   << "Automation Settings Legacy: text:old\n"
			   << "[Aegisub Project Garbage]\n"
			   << "Automation Settings Legacy: text:replacement\n"
			   << "Automation Settings  Leading: text:name\n"
			   << "Automation Settings Empty: \n"
			   << "Automation Settings Unknown: text:雪#3A#7C#23#2C#20#20\n"
			   << "Automation Settings Raw:   text:trimmed  \t\n"
			   << "[Events]\n"
			   << "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,literal subtitle\n";
		output.close();
		ASSERT_TRUE(output);
	}

	AssFile reopened = ReadAssFileForCore(path, "UTF-8");
	std::map<std::string, std::string> const expected{
		{" Leading", "text:name"},
		{"Empty", ""},
		{"Legacy", "text:replacement"},
		{"Raw", "text:trimmed"},
		{"Unknown", "text:雪#3A#7C#23#2C#20#20"}};
	EXPECT_EQ(expected, reopened.Properties.automation_settings);
	ASSERT_EQ(1U, reopened.Events.size());
	EXPECT_EQ("literal subtitle", reopened.Events.front().Text.get());
}

class ass_automation_settings_save : public testing::TestWithParam<bool> {};

TEST_P(ass_automation_settings_save, writes_literal_settings_independently_of_ui_state) {
	AssFile file;
	file.LoadDefault();
	file.Properties.automation_settings = {
		{"Unknown#3A#7C#23#2C", "text:雪#3A#7C#23#2C#20"},
		{"Empty", ""},
		{" Leading", "text:name"}};
	file.Properties.video_position = 123;
	auto const path = agi::fs::UniquePath(
		std::filesystem::temp_directory_path() / "aegisub-settings-writer-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	AssWriteOptions options;
	options.write_project_garbage = true;
	options.write_ui_state = GetParam();
	WriteAssFileForCore(&file, path, agi::vfr::Framerate(), "UTF-8", options);

	std::ifstream input(path, std::ios::binary);
	ASSERT_TRUE(input.is_open());
	std::vector<std::string> actual;
	bool wrote_video_position = false;
	for (std::string line; std::getline(input, line);) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.starts_with("Automation Settings ")) actual.push_back(line);
		if (line == "Video Position: 123") wrote_video_position = true;
	}
	std::vector<std::string> const expected{
		"Automation Settings  Leading: text:name",
		"Automation Settings Empty: ",
		"Automation Settings Unknown#3A#7C#23#2C: text:雪#3A#7C#23#2C#20"};
	EXPECT_EQ(expected, actual);
	EXPECT_EQ(GetParam(), wrote_video_position);
}

TEST_P(ass_automation_settings_save, reopens_settings_into_a_fresh_assfile) {
	auto const path = agi::fs::UniquePath(
		std::filesystem::temp_directory_path() / "aegisub-settings-reopen-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	{
		AssFile original;
		original.LoadDefault();
		original.Events.front().Text = "saved project subtitle";
		original.Properties.automation_settings = {
			{"Unknown#3A#7C#23#2C", "text:雪#3A#7C#23#2C#20#20"},
			{"Empty", ""},
			{" Leading", "text:identity"}};
		AssFile snapshot(original);
		AssWriteOptions options;
		options.write_project_garbage = true;
		options.write_ui_state = GetParam();
		WriteAssFileForCore(&snapshot, path, agi::vfr::Framerate(), "UTF-8", options);
	}

	AssFile reopened;
	ReadAssFileForCore(&reopened, path, "UTF-8");
	std::map<std::string, std::string> const expected{
		{" Leading", "text:identity"},
		{"Empty", ""},
		{"Unknown#3A#7C#23#2C", "text:雪#3A#7C#23#2C#20#20"}};
	EXPECT_EQ(expected, reopened.Properties.automation_settings);
	ASSERT_EQ(1U, reopened.Events.size());
	EXPECT_EQ("saved project subtitle", reopened.Events.front().Text.get());
}

TEST_P(ass_automation_settings_save, omits_settings_when_project_metadata_is_disabled) {
	AssFile file;
	file.LoadDefault();
	file.Properties.automation_settings = {{"Filter", "text:not exported"}};
	auto const path = agi::fs::UniquePath(
		std::filesystem::temp_directory_path() / "aegisub-settings-excluded-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	AssWriteOptions options;
	options.write_ui_state = GetParam();
	WriteAssFileForCore(&file, path, agi::vfr::Framerate(), "UTF-8", options);

	std::ifstream input(path, std::ios::binary);
	ASSERT_TRUE(input.is_open());
	std::string const text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
	EXPECT_EQ(std::string::npos, text.find("[Aegisub Project Garbage]"));
	EXPECT_EQ(std::string::npos, text.find("Automation Settings "));
	EXPECT_EQ(std::string::npos, text.find("text:not exported"));
}

INSTANTIATE_TEST_SUITE_P(with_and_without_ui_state, ass_automation_settings_save, testing::Bool());

TEST(ass_project_garbage, export_snapshot_omits_project_garbage) {
	AssFile original;
	original.LoadDefault();
	original.Properties = SampleProjectProperties();
	original.Events.front().Text = "exported subtitle";
	AssFile snapshot(original);
	ASSERT_EQ("media/video.mkv", snapshot.Properties.video_file);
	auto const path = agi::fs::UniquePath(
		std::filesystem::temp_directory_path() / "aegisub-project-garbage-export-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	WriteAssFileForCore(&snapshot, path, agi::vfr::Framerate(), "UTF-8", AssWriteOptions{});

	std::ifstream input(path, std::ios::binary);
	ASSERT_TRUE(input.is_open());
	std::string const text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
	EXPECT_EQ(std::string::npos, text.find("[Aegisub Project Garbage]"));
	EXPECT_EQ(std::string::npos, text.find("media/video.mkv"));
	EXPECT_EQ(std::string::npos, text.find("Automation Settings "));
	EXPECT_NE(std::string::npos, text.find("exported subtitle"));
}

TEST(ass_project_garbage, parses_embedded_secondary_subtitle_identity) {
	AssFile file;
	AssParser parser(&file, 1);
	parser.AddLine("[Aegisub Project Garbage]");
	parser.AddLine("Secondary Subtitles Source: embedded");
	parser.AddLine("Secondary Subtitles Track: 2");
	parser.AddLine("Secondary Subtitles Codec: S_TEXT/ASS");
	parser.AddLine("Secondary Subtitles File Identity: v1:1024:123456:0123456789abcdef");
	EXPECT_EQ("embedded", file.Properties.secondary_subtitles_source);
	EXPECT_EQ("2", file.Properties.secondary_subtitles_track);
	EXPECT_EQ("S_TEXT/ASS", file.Properties.secondary_subtitles_codec);
	EXPECT_EQ("v1:1024:123456:0123456789abcdef", file.Properties.secondary_subtitles_file_identity);
}

class ass_secondary_selection_save : public testing::TestWithParam<std::tuple<bool, bool>> {};

TEST_P(ass_secondary_selection_save, round_trips_selection_only_with_ui_state) {
	auto const [write_project, write_ui] = GetParam();
	bool const keep_selection = write_project && write_ui;
	AssFile file;
	file.LoadDefault();
	file.Events.front().Text = "saved primary Ω";
	file.Properties.video_file = "../media/example.mkv";
	file.Properties.secondary_subtitles_source = "embedded";
	file.Properties.secondary_subtitles_track = "2";
	file.Properties.secondary_subtitles_codec = "S_TEXT/ASS";
	file.Properties.secondary_subtitles_file_identity = "v1:1024:123456:0123456789abcdef";
	AssFile snapshot(file);
	auto const path = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-secondary-selection-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	AssWriteOptions options;
	options.write_project_garbage = write_project;
	options.write_ui_state = write_ui;
	WriteAssFileForCore(&snapshot, path, agi::vfr::Framerate(), "UTF-8", options);
	std::ifstream input(path, std::ios::binary);
	ASSERT_TRUE(input.is_open());
	std::string const text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
	for (auto const *line : {"Secondary Subtitles Source: embedded", "Secondary Subtitles Track: 2", "Secondary Subtitles Codec: S_TEXT/ASS", "Secondary Subtitles File Identity: v1:1024:123456:0123456789abcdef"}) {
		if (keep_selection)
			EXPECT_NE(std::string::npos, text.find(line));
		else
			EXPECT_EQ(std::string::npos, text.find(line));
	}
	AssFile reopened;
	ReadAssFileForCore(&reopened, path, "UTF-8");
	EXPECT_EQ(write_project ? "../media/example.mkv" : "", reopened.Properties.video_file);
	EXPECT_EQ(keep_selection ? "embedded" : "", reopened.Properties.secondary_subtitles_source);
	EXPECT_EQ(keep_selection ? "2" : "", reopened.Properties.secondary_subtitles_track);
	EXPECT_EQ(keep_selection ? "S_TEXT/ASS" : "", reopened.Properties.secondary_subtitles_codec);
	EXPECT_EQ(keep_selection ? "v1:1024:123456:0123456789abcdef" : "", reopened.Properties.secondary_subtitles_file_identity);
	ASSERT_EQ(1u, reopened.Events.size());
	EXPECT_EQ("saved primary Ω", reopened.Events.front().Text.get());
	EXPECT_EQ("embedded", file.Properties.secondary_subtitles_source);
	EXPECT_EQ("v1:1024:123456:0123456789abcdef", file.Properties.secondary_subtitles_file_identity);
}

INSTANTIATE_TEST_SUITE_P(project_and_ui_state, ass_secondary_selection_save, testing::Combine(testing::Bool(), testing::Bool()));

TEST(ass_project_garbage, omits_absent_optional_secondary_selection) {
	AssFile file;
	file.LoadDefault();
	auto const path = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-secondary-empty-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	AssWriteOptions options;
	options.write_project_garbage = true;
	options.write_ui_state = true;
	WriteAssFileForCore(&file, path, agi::vfr::Framerate(), "UTF-8", options);
	std::ifstream input(path, std::ios::binary);
	ASSERT_TRUE(input.is_open());
	std::string const text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
	EXPECT_EQ(std::string::npos, text.find("Secondary Subtitles Source:"));
	EXPECT_EQ(std::string::npos, text.find("Secondary Subtitles Track:"));
	EXPECT_EQ(std::string::npos, text.find("Secondary Subtitles Codec:"));
	EXPECT_EQ(std::string::npos, text.find("Secondary Subtitles File Identity:"));
}

TEST(ass_project_garbage, can_omit_secondary_file_reference_without_mutating_properties) {
	AssFile file;
	file.LoadDefault();
	file.Properties.secondary_subtitles_file = "../secondary.ass";
	auto const path = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-secondary-reference-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
	});
	AssWriteOptions options;
	options.write_project_garbage = true;
	options.write_ui_state = true;
	options.write_secondary_subtitles_reference = false;
	WriteAssFileForCore(&file, path, agi::vfr::Framerate(), "UTF-8", options);
	std::ifstream input(path, std::ios::binary);
	ASSERT_TRUE(input.is_open());
	std::string const text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
	EXPECT_EQ(std::string::npos, text.find("Secondary Subtitles File:"));
	EXPECT_EQ("../secondary.ass", file.Properties.secondary_subtitles_file);
}

TEST(ass_project_garbage, parses_secondary_subtitles_file) {
	AssFile file;
	AssParser parser(&file, 1);

	parser.AddLine("[Aegisub Project Garbage]");
	parser.AddLine("Secondary Subtitles File: ../secondary.ass");

	EXPECT_EQ("../secondary.ass", file.Properties.secondary_subtitles_file);
	EXPECT_TRUE(file.Properties.secondary_subtitles_source.empty());
	EXPECT_TRUE(file.Properties.secondary_subtitles_track.empty());
	EXPECT_TRUE(file.Properties.secondary_subtitles_codec.empty());
	EXPECT_TRUE(file.Properties.secondary_subtitles_file_identity.empty());
}

TEST(ass_project_garbage, replaces_embedded_nul_with_unicode_replacement_character) {
	AssFile file;
	AssParser parser(&file, 1);
	std::string line = "Secondary Subtitles File: secondary";
	line.push_back('\0');
	line += ".ass";

	parser.AddLine("[Aegisub Project Garbage]");
	parser.AddLine(line);

	EXPECT_EQ(std::string("secondary") + "\xEF\xBF\xBD" + ".ass", file.Properties.secondary_subtitles_file);
}

TEST(ass_extradata, replaces_embedded_nul_with_unicode_replacement_character) {
	AssFile file;
	AssParser parser(&file, 1);
	std::string line = "Data: 7,ow";
	line.push_back('\0');
	line += "ner,eval";
	line.push_back('\0');
	line += "ue";

	parser.AddLine("[Aegisub Extradata]");
	parser.AddLine(line);

	ASSERT_EQ(1u, file.Extradata.size());
	EXPECT_EQ(7u, file.Extradata.front().id);
	EXPECT_EQ(std::string("ow") + "\xEF\xBF\xBD" + "ner", file.Extradata.front().key);
	EXPECT_EQ(std::string("val") + "\xEF\xBF\xBD" + "ue", file.Extradata.front().value);
}

TEST(ass_parser, preserves_embedded_nul_in_event_text) {
	AssFile file;
	AssParser parser(&file, 1);
	std::string line = "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,before";
	line.push_back('\0');
	line += "after";

	parser.AddLine("[Events]");
	parser.AddLine(line);

	ASSERT_EQ(1u, file.Events.size());
	EXPECT_EQ(std::string("before\0after", 12), file.Events.front().Text.get());
}

TEST(ass_parser, accepts_section_headers_with_surrounding_whitespace) {
	AssFile file;
	AssParser parser(&file, 1);

	parser.AddLine("  [Events]  ");
	parser.AddLine("Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,ok");

	ASSERT_EQ(1u, file.Events.size());
	EXPECT_EQ("ok", file.Events.front().Text.get());
}

TEST(ass_parser, accepts_script_type_with_compatible_suffix) {
	AssFile file;
	AssParser parser(&file, 0);

	parser.AddLine("[Script Info]");
	parser.AddLine("ScriptType: generated by tool v4.00+");
	parser.AddLine("[Events]");
	parser.AddLine("Dialogue: 9,0:00:00.00,0:00:01.00,Default,,0,0,0,,ass");

	ASSERT_EQ(1u, file.Events.size());
	EXPECT_EQ(9, file.Events.front().Layer);
}

TEST(ass_parser, rejects_v4pp_script_type) {
	AssFile file;
	AssParser parser(&file, 1);

	parser.AddLine("[Script Info]");
	EXPECT_THROW(parser.AddLine("ScriptType: v4.00++"), SubtitleFormatParseError);
}

TEST(ass_parser, ignores_custom_event_format_order) {
	AssFile file;
	AssParser parser(&file, 1);

	parser.AddLine("[Events]");
	parser.AddLine("Format: Text, Effect, MarginV, MarginR, MarginL, Name, Style, End, Start, Layer");
	parser.AddLine("Dialogue: 7,0:00:01.00,0:00:02.00,StyleName,Actor,11,22,33,fx,hello");

	ASSERT_EQ(1u, file.Events.size());
	auto const& line = file.Events.front();
	EXPECT_EQ(7, line.Layer);
	EXPECT_EQ(1000, line.Start);
	EXPECT_EQ(2000, line.End);
	EXPECT_EQ("StyleName", line.Style.get());
	EXPECT_EQ("Actor", line.Actor.get());
	EXPECT_EQ(11, line.Margin[0]);
	EXPECT_EQ(22, line.Margin[1]);
	EXPECT_EQ(33, line.Margin[2]);
	EXPECT_EQ("fx", line.Effect.get());
	EXPECT_EQ("hello", line.Text.get());
	ASSERT_EQ(1u, parser.CompatibilityWarnings().size());
	EXPECT_NE(std::string::npos, parser.CompatibilityWarnings().front().find("Custom Event Format"));
}

TEST(ass_parser, ignores_custom_style_format_order) {
	AssFile file;
	AssParser parser(&file, 1);

	parser.AddLine("[V4+ Styles]");
	parser.AddLine("Format: Encoding, MarginV, MarginR, MarginL, Alignment, Shadow, Outline, BorderStyle, Angle, Spacing, ScaleY, ScaleX, StrikeOut, Underline, Italic, Bold, BackColour, OutlineColour, SecondaryColour, PrimaryColour, Fontsize, Fontname, Name");
	parser.AddLine("Style: Fixed,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H64000000,-1,0,0,0,100,100,0,0,1,2,2,2,10,20,30,1");

	ASSERT_EQ(1u, file.Styles.size());
	auto const& style = file.Styles.front();
	EXPECT_EQ("Fixed", style.name);
	EXPECT_EQ("Arial", style.font);
	EXPECT_DOUBLE_EQ(48.0, style.fontsize);
	EXPECT_TRUE(style.bold);
	EXPECT_FALSE(style.italic);
	EXPECT_EQ(10, style.Margin[0]);
	EXPECT_EQ(20, style.Margin[1]);
	EXPECT_EQ(30, style.Margin[2]);
	EXPECT_EQ(1, style.encoding);
	ASSERT_EQ(1u, parser.CompatibilityWarnings().size());
	EXPECT_NE(std::string::npos, parser.CompatibilityWarnings().front().find("Custom Style Format"));
}

TEST(ass_parser, accepts_standard_format_lines_without_compatibility_warning) {
	AssFile file;
	AssParser parser(&file, 1);

	parser.AddLine("[V4+ Styles]");
	parser.AddLine("Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding");
	parser.AddLine("Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H64000000,-1,0,0,0,100,100,0,0,1,2,2,2,10,20,30,1");
	parser.AddLine("[Events]");
	parser.AddLine("Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text");
	parser.AddLine("Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,ok");

	EXPECT_TRUE(parser.CompatibilityWarnings().empty());
}
