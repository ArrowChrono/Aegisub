#include "gacui_owned_io.h"
#include "gacui_test_services.h"
#include "gacui_window_capture.h"
#include "gacui_text_drag_probe.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "ass_style.h"
#include "ass_style_storage.h"
#include "charset_choice.h"
#include "translation_context_guard.h"
#include "font_family_catalog_cache.h"
#include "default_config.h"
#include "options.h"
#include "ui/gacui/ass_syntax_style.h"
#include "ui/gacui/autosave_recovery_dialog.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/font_picker_dialog.h"
#include "ui/gacui/preferences_dialog.h"
#include "AegisubPreferences.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/workspace_layout.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/text_import_options_dialog.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/progress_dialog.h"
#include "subtitle_format_microdvd.h"
#include "subtitle_format_mkv.h"
#include "subtitle_format_txt.h"
#include "subtitle_timing_ops.h"
#include "ui_services.h"

#include <libaegisub/character_count.h>
#include <libaegisub/charset_conv.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/spellchecker.h>
#include <libaegisub/vfr.h>

#include <boost/locale/boundary/facets.hpp>
#include <boost/locale/generator.hpp>

#include <GacUI.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <coroutine>
#include <exception>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <locale>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using aegisub::gacui::ColorPickerAction;
using aegisub::gacui::ColorSlot;
using aegisub::gacui::EditorAction;
using aegisub::gacui::FontPickerAction;
using aegisub::gacui::FormatColorText;
using aegisub::gacui::ParseColorText;
using aegisub::gacui::SubtitleDocument;
using aegisub::gacui::SubtitleTextSelection;
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;

void Require(bool condition, std::string_view message) {
	if (!condition) {
		throw std::runtime_error(std::string(message));
	}
}

template <class Action>
void RequireFailure(Action&& action, std::string_view message) {
	bool failed = false;
	try {
		action();
	}
	catch (agi::Exception const&) {
		failed = true;
	}
	catch (std::exception const&) {
		failed = true;
	}
	Require(failed, message);
}

std::string ReadBytes(agi::fs::path const& path) {
	std::ifstream stream(path, std::ios::binary);
	Require(static_cast<bool>(stream), "Could not read a required editor artifact");
	return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string LongText(std::string_view prefix) {
	return std::string(prefix) + R"( {\u1})" + std::string(5000, 'x') + " 你好 🌏\\N日本語, café";
}

vl::WString ToGac(std::string const& value) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(value.data()), static_cast<vl::vint>(value.size())));
}

std::string FromGac(vl::WString const& value) {
	auto utf8 = vl::wtou8(value);
	return {reinterpret_cast<char const *>(utf8.Buffer()), static_cast<std::size_t>(utf8.Length())};
}

void WriteFixture(agi::fs::path const& path) {
	std::ofstream out(path, std::ios::binary);
	out << R"([Script Info]
Title: Editable 字幕 fixture
ScriptType: v4.00+
PlayResX: 1280
PlayResY: 720
WrapStyle: 2
UnknownField: retained value

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,27,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,1,2,11,22,33,1

[Aegisub Project Garbage]
Audio File: audio.wav
Video File: video.mkv
Scroll Position: 7
Active Line: 1

[Aegisub Extradata]
Data: 0,editor.key,epayload

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 3,0:00:01.23,0:00:04.56,Default,語り手,0011,0022,0033,review,{=0})"
		<< LongText("Original") << "\nComment: 5,0:00:05.00,0:00:06.50,Default,Reviewer,0000,0000,0000,,Unchanged comment\n";
	Require(static_cast<bool>(out), "Could not create the metadata-rich ASS artifact");
}

void WriteViewportFixture() {
	std::ofstream out("viewport.ass", std::ios::binary);
	out << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	for (int row = 0; row < 200; ++row) {
		out << "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0000,0000,0000,,row-" << row << '\n';
	}
	Require(static_cast<bool>(out), "Could not create the editor viewport fixture");
}

// One row carries an override block, a non-BMP character and an ASS line break,
// so a toggle can be pinned to exact text: the {\u1} block is units 0-4 and the
// two ideographs that follow are units 5-7.
void WriteStyleOverrideFixture() {
	std::ofstream out("style-toggle.ass", std::ios::binary);
	out << R"ASS([Script Info]
ScriptType: v4.00+

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:01.00,0:00:04.00,Default,,0000,0000,0000,,{\u1}你好 🌏\N日本語, café
Comment: 0,0:00:05.00,0:00:06.00,Default,,0000,0000,0000,,kept comment
Dialogue: 0,0:00:07.00,0:00:08.00,Default,,0000,0000,0000,,Third row
)ASS";
	Require(static_cast<bool>(out), "Could not create the style toggle fixture");
}

void WriteKaraokeEditorFixture() {
	std::ofstream out("karaoke-editor.ass", std::ios::binary);
	out << R"ASS([Script Info]
ScriptType: v4.00+
UnknownField: retained karaoke metadata

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1

[Aegisub Extradata]
Data: 0,editor.karaoke,epayload

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 3,0:00:01.00,0:00:04.00,Default,語り手,0011,0022,0033,review,{=0}{\i1\k50}甲🌏{\k100}乙é{\ko50}尾
Comment: 0,0:00:05.00,0:00:06.00,Default,,0000,0000,0000,,kept comment
Comment: 7,0:00:07.00,0:00:08.00,Default,歌い手,0044,0055,0066,chant,{\kt20\K30}日本{\kf20}語
Dialogue: 0,0:00:09.00,0:00:10.00,Default,,0000,0000,0000,,{\k10}single syllable
)ASS";
	Require(static_cast<bool>(out), "Could not create the karaoke editor fixture");
}

void WriteTtxtFixture(agi::fs::path const& path, bool version11) {
	std::ofstream out(path, std::ios::binary);
	if (version11) {
		std::u16string_view const xml = uR"(<?xml version="1.0" encoding="UTF-16"?>
<TextStream version="1.1">
<TextStreamHeader width="640" height="480"/>
<TextSample sampleTime="00:00:01.250"><![CDATA[café Ω
日本語 😀]]></TextSample>
<TextSample sampleTime="00:00:03.500"></TextSample>
<TextSample sampleTime="00:00:05.000">مرحبا &amp; tail</TextSample>
<TextSample sampleTime="00:00:06.000">Last {\i1}literal</TextSample>
</TextStream>)";
		out.put(static_cast<char>(0xff));
		out.put(static_cast<char>(0xfe));
		for (char16_t unit : xml) {
			out.put(static_cast<char>(unit & 0xff));
			out.put(static_cast<char>(unit >> 8));
		}
	}
	else {
		out << R"(<?xml version="1.0" encoding="UTF-8"?>
<TextStream version="1.0">
<TextStreamHeader width="640" height="480"/>
<TextSample sampleTime="00:00:01.250" text="'café Ω' '日本語 😀'"/>
<TextSample sampleTime="00:00:03.500" text=""/>
<TextSample sampleTime="00:00:05.000" text="'مرحبا &amp; tail'"/>
<TextSample sampleTime="00:00:06.000" text="'Last {\i1}literal'"/>
</TextStream>)";
	}
	Require(static_cast<bool>(out), "Could not create the TTXT input artifact");
}

void RequireTtxtRows(AssFile const& file) {
	std::array<std::string_view, 3> const text{R"(café Ω\N日本語 😀)", "مرحبا & tail", R"(Last {\i1}literal)"};
	std::array<int, 3> const starts{1250, 5000, 6000};
	std::array<int, 3> const ends{3500, 6000, 35999990};
	Require(file.Events.size() == 3 && !file.Styles.empty(), "TTXT input lost nonempty samples or its default styles");
	std::size_t index = 0;
	for (auto const& line : file.Events) {
		Require(line.Text.get() == text[index] && line.Start == starts[index] && line.End == ends[index] &&
					!line.Comment && line.Layer == 0 && line.Style.get() == "Default" && line.Actor.get().empty() &&
					line.Effect.get().empty() && line.Margin == std::array<int, 3>{0, 0, 0},
				"TTXT sample text, empty-sample boundary, terminal time or default event metadata differs");
		++index;
	}
}

constexpr char TxtOptionsDefaults[] = R"({"Tool":{"Import":{"Text":{"Actor Separator":":","Comment Starter":"#","Include Blank":false}}},"Subtitle":{"Default Resolution":{"Auto":false,"Width":640,"Height":480}},"Subtitle Format":{"TXT":{"Default Style Catalog":""}}})";

void WriteTxtFixture(agi::fs::path const& path) {
	std::ofstream out(path, std::ios::binary);
	out << "  prologue Ω😀  \r\n語り手 = 你好 😀  \r\n\tcontinued 日本語\r\n//  review = literal é\r\n\r\n \t\r\nSecond= مرحبا\r\ntail without actor";
	Require(static_cast<bool>(out), "Could not create the representative TXT artifact");
}

void RequireTxtRows(AssFile const& file, bool include_blank) {
	struct Row {
		std::string_view text, actor;
		bool comment;
	};
	std::vector<Row> expected{
		{.text = "prologue Ω😀  ", .actor = "", .comment = false},
		{.text = "你好 😀  ", .actor = "語り手", .comment = false},
		{.text = "continued 日本語", .actor = "語り手", .comment = false},
		{.text = "review = literal é", .actor = "", .comment = true}};
	if (include_blank)
		expected.push_back({.text = "", .actor = "", .comment = true});
	expected.push_back({.text = "", .actor = "", .comment = true});
	expected.push_back({.text = "مرحبا", .actor = "Second", .comment = false});
	expected.push_back({.text = "tail without actor", .actor = "Second", .comment = false});
	Require(file.Events.size() == expected.size() && !file.Styles.empty(), "TXT import lost its row inventory or initial styles");
	std::size_t index = 0;
	for (auto const& line : file.Events) {
		auto const& row = expected[index++];
		Require(line.Text.get() == row.text && line.Actor.get() == row.actor && line.Comment == row.comment &&
					line.Start == 0 && line.End == 0 && line.Style.get() == "Default" && line.Layer == 0 &&
					line.Effect.get().empty() && line.Margin == std::array<int, 3>{0, 0, 0},
				"TXT import changed actor carry, comment precedence, whitespace, multilingual text or untimed event fields");
	}
}

void RequireExplicitCharsetTxtRows(AssFile const& file) {
	struct Row {
		std::string_view text, actor;
		bool comment;
	};
	std::array<Row, 8> const expected{{{.text = "prologue café €  ", .actor = "", .comment = false},
									   {.text = "“été” français  ", .actor = "Narrateur", .comment = false},
									   {.text = "continued español niño", .actor = "Narrateur", .comment = false},
									   {.text = "review = literal Grüße", .actor = "", .comment = true},
									   {.text = "", .actor = "", .comment = true},
									   {.text = "", .actor = "", .comment = true},
									   {.text = "acción", .actor = "Second", .comment = false},
									   {.text = "café tail without actor", .actor = "Second", .comment = false}}};
	Require(file.Events.size() == expected.size(), "Explicit TXT charset changed actor/comment/blank row inventory");
	std::size_t index = 0;
	for (auto const& line : file.Events) {
		auto const& row = expected[index++];
		Require(line.Text.get() == row.text && line.Actor.get() == row.actor && line.Comment == row.comment &&
					line.Start.GetMillisecond() == 0 && line.End.GetMillisecond() == 0 && line.Style.get() == "Default" && line.Layer == 0 &&
					line.Effect.get().empty() && line.Margin == std::array<int, 3>{0, 0, 0} && line.ExtradataIds.get().empty(),
				"Explicit TXT charset changed literal accents, actor carry, comment priority, whitespace or untimed fields");
	}
}

void RequireAssConversionEventBytes(agi::fs::path const& path, std::vector<AssDialogue> const& expected) {
	std::ifstream stream(path, std::ios::binary);
	Require(static_cast<bool>(stream), "Could not read the converted ASS event bytes");
	std::vector<std::string> actual;
	for (std::string line; std::getline(stream, line);) {
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		if (line.starts_with("Dialogue:") || line.starts_with("Comment:"))
			actual.push_back(std::move(line));
	}
	Require(!stream.bad() && actual.size() == expected.size(), "ASS conversion changed its serialized event inventory");
	for (std::size_t row = 0; row < expected.size(); ++row)
		Require(actual[row] == expected[row].GetEntryData(), "ASS conversion changed serialized event fields, whitespace or order at row " + std::to_string(row));
}

void RequireMatroskaAss(AssFile const& file) {
	std::array<std::string, 4> const events{
		R"(Dialogue: 3,0:00:01.23,0:00:03.45,Default,語り手,0011,0022,0033,review,{=0}{\i1}你好 Ω\N日本語 😀)",
		"Dialogue: 7,0:00:04.56,0:00:06.78,Review,Reviewer,0044,0055,0066,note,café & literal {x}",
		"Dialogue: 0,0:00:07.89,0:00:09.01,Default,,0000,0000,0000,,مرحبا tail",
		R"(Dialogue: 2,0:00:10.12,0:00:11.34,Review,歌手,0077,0088,0099,carry,{\bord2}Final 🌏, comma)"};
	std::array<int, 4> const starts{1230, 4560, 7890, 10120};
	std::array<int, 4> const ends{3450, 6780, 9010, 11340};
	Require(file.Events.size() == events.size(), "Matroska ASS import changed its event inventory");
	std::size_t row = 0;
	for (auto const& line : file.Events) {
		Require(line.GetEntryData() == AssDialogue(events[row]).GetEntryData() && line.Start.GetMillisecond() == starts[row] &&
					line.End.GetMillisecond() == ends[row],
				"Matroska ASS packet fields, extradata references, Unicode or exact times changed at row " + std::to_string(row));
		++row;
	}
	Require(file.GetScriptInfo("Title") == "Embedded Matroska fixture Ω" && file.GetScriptInfo("PlayResX") == "1280" &&
				file.GetScriptInfo("PlayResY") == "720" && file.GetScriptInfo("WrapStyle") == "2" &&
				file.GetScriptInfo("ScaledBorderAndShadow") == "yes" && file.GetScriptInfo("UnknownField") == "retained embedded metadata",
			"Matroska ASS import replaced or discarded codec-private script metadata");
	std::array<std::string, 2> const styles{
		"Style: Default,Arial,27,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,1,2,11,22,33,1",
		"Style: Review,Noto Sans,31,&H00112233,&H000000FF,&H00000000,&H00000000,-1,0,0,0,110,95,1,0,1,3,2,8,44,55,66,1"};
	Require(file.Styles.size() == styles.size(), "Matroska ASS import changed its codec-private style inventory");
	row = 0;
	for (auto const& style : file.Styles)
		Require(style.GetEntryData() == AssStyle(styles[row++]).GetEntryData(), "Matroska ASS import changed embedded style fields");
	Require(file.Extradata.size() == 1 && file.Extradata[0].id == 0 && file.Extradata[0].key == "intake.key" && file.Extradata[0].value == "payload",
			"Matroska ASS import lost codec-private extradata values");
}

void RequireCharsetAss(AssFile const& file, bool ssa = false) {
	std::array<std::string, 4> const events{
		ssa ? R"(Dialogue: 0,0:00:01.23,0:00:03.45,Default,Narrateur,0011,0022,0033,review,{\i1}café €\Nfrançais “été”)" : R"(Dialogue: 3,0:00:01.23,0:00:03.45,Default,Narrateur,0011,0022,0033,review,{=0}{\i1}café €\Nfrançais “été”)",
		ssa ? "Dialogue: 0,0:00:04.56,0:00:06.78,Review,Señor,0044,0055,0066,note,Español: niño, acción" : "Dialogue: 7,0:00:04.56,0:00:06.78,Review,Señor,0044,0055,0066,note,Español: niño, acción",
		"Comment: 0,0:00:07.89,0:00:09.01,Default,,0000,0000,0000,,réservé comment",
		ssa ? R"(Dialogue: 0,0:00:10.12,0:00:11.34,Review,Sänger,0077,0088,0099,carry,{\bord2}Grüße, Straße)" : R"(Dialogue: 2,0:00:10.12,0:00:11.34,Review,Sänger,0077,0088,0099,carry,{\bord2}Grüße, Straße)"};
	std::array<int, 4> const starts{1230, 4560, 7890, 10120}, ends{3450, 6780, 9010, 11340};
	Require(file.Events.size() == events.size(), "Explicit charset import changed its ASS/SSA event inventory");
	std::size_t row = 0;
	for (auto const& line : file.Events) {
		Require(line.GetEntryData() == AssDialogue(events[row]).GetEntryData() && line.Start.GetMillisecond() == starts[row] &&
					line.End.GetMillisecond() == ends[row],
				"Explicit charset import changed literal ASS/SSA text, comment, metadata, extradata reference or time at row " + std::to_string(row));
		++row;
	}
	Require(file.GetScriptInfo("Title") == (ssa ? "Legacy charset café €" : "Explicit charset café €") &&
				file.GetScriptInfo("PlayResX") == (ssa ? "1024" : "1280") && file.GetScriptInfo("PlayResY") == (ssa ? "576" : "720") &&
				file.GetScriptInfo("WrapStyle") == "2" && file.GetScriptInfo("UnknownField") == (ssa ? "retained SSA charset metadata" : "retained legacy charset metadata"),
			"Explicit charset import changed decoded script metadata or resolution");
	std::array<std::string, 2> const styles = ssa ? std::array<std::string, 2>{
														"Style: Default,Arial,27,16777215,255,0,0,0,0,1,2,1,2,11,22,33,0,1",
														"Style: Review,Tahoma,31,3351057,255,0,0,-1,0,1,3,2,8,44,55,66,0,1"}
												  : std::array<std::string, 2>{"Style: Default,Arial,27,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,1,2,11,22,33,1", "Style: Review,Tahoma,31,&H00112233,&H000000FF,&H00000000,&H00000000,-1,0,0,0,110,95,1,0,1,3,2,8,44,55,66,1"};
	Require(file.Styles.size() == styles.size(), "Explicit charset import changed its style inventory");
	row = 0;
	for (auto const& style : file.Styles)
		Require(style.GetEntryData() == AssStyle(styles[row++], !ssa).GetEntryData(), "Explicit charset import changed complete decoded style fields");
	if (ssa)
		Require(file.Extradata.empty(), "Explicit SSA charset import invented ASS extradata");
	else
		Require(file.Extradata.size() == 1 && file.Extradata[0].id == 0 && file.Extradata[0].key == "charset.key" && file.Extradata[0].value == "payload-café" &&
					file.GetScriptInfo("ScaledBorderAndShadow") == "yes",
				"Explicit ASS charset import lost decoded extradata or border metadata");
}

void RequireCharsetSrt(AssFile const& file) {
	std::array<std::string_view, 4> const text{R"(UTF16 日本語 😀\Nfrançais café €)", "Español: niño & literal {x}", "مرحبا tail", "Final UTF16 🌏, comma"};
	std::array<int, 4> const starts{125, 2345, 6789, 10013}, ends{1875, 4567, 8901, 11237};
	Require(file.Events.size() == text.size(), "Explicit charset SRT import changed its event inventory");
	std::size_t row = 0;
	for (auto const& line : file.Events) {
		Require(line.Text.get() == text[row] && line.Start.GetMillisecond() == starts[row] && line.End.GetMillisecond() == ends[row] &&
					!line.Comment && line.Layer == 0 && line.Style.get() == "Default" && line.Actor.get().empty() && line.Effect.get().empty() &&
					line.Margin == std::array<int, 3>{0, 0, 0},
				"Explicit charset SRT import changed independent multilingual text, exact milliseconds or metadata at row " + std::to_string(row));
		++row;
	}
}

int CharsetChoiceIndex(std::string const& name) {
	auto const& choices = agi::charset::GetEncodingsList<std::vector<std::string>>();
	auto const found = std::ranges::find(choices, name);
	Require(found != choices.end(), "The linked charset provider does not support a required fixture encoding: " + name);
	return static_cast<int>(std::distance(choices.begin(), found));
}

void WriteMicroDvdFixture(agi::fs::path const& path, bool embedded_fps = true) {
	std::ofstream out(path, std::ios::binary);
	if (embedded_fps)
		out << "{1}{1}25.000000\r\n";
	out << "{25}{49}你好 Ω|日本語 😀\r\nignored non-event line\r\n[50][74]{y:i}literal tags & tail\r\n{75}{99}مرحبا é";
	Require(static_cast<bool>(out), "Could not create the representative MicroDVD artifact");
}

void RequireMicroDvdRows(AssFile const& file, std::array<int, 3> starts, std::array<int, 3> ends) {
	std::array<std::string_view, 3> const text{R"(你好 Ω\N日本語 😀)", "{y:i}literal tags & tail", "مرحبا é"};
	Require(file.Events.size() == text.size() && !file.Styles.empty(), "MicroDVD import lost its event inventory or initial styles");
	std::size_t row = 0;
	for (auto const& line : file.Events) {
		Require(line.Text.get() == text[row] && line.Start.GetMillisecond() == starts[row] && line.End.GetMillisecond() == ends[row] && !line.Comment &&
					line.Actor.get().empty() && line.Style.get() == "Default" && line.Layer == 0 && line.Effect.get().empty() &&
					line.Margin == std::array<int, 3>{0, 0, 0},
				"MicroDVD import changed frame-boundary times, line breaks, literal tags, multilingual text or event metadata at row " + std::to_string(row) +
					": actual=" + std::to_string(line.Start.GetMillisecond()) + "/" + std::to_string(line.End.GetMillisecond()) +
					", expected=" + std::to_string(starts[row]) + "/" + std::to_string(ends[row]));
		++row;
	}
}

void RequireExplicitCharsetSubRows(AssFile const& file, std::array<int, 4> const& starts, std::array<int, 4> const& ends) {
	std::array<std::string_view, 4> const text{R"(café €\Nfrançais “été”)", "{y:i}Español niño", "Grüße, Straße", "Last acción"};
	Require(file.Events.size() == text.size(), "Explicit MicroDVD charset changed its event inventory");
	std::size_t row = 0;
	for (auto const& line : file.Events) {
		Require(line.Text.get() == text[row] && line.Start.GetMillisecond() == starts[row] && line.End.GetMillisecond() == ends[row] && !line.Comment &&
					line.Actor.get().empty() && line.Style.get() == "Default" && line.Layer == 0 && line.Effect.get().empty() && line.Margin == std::array<int, 3>{0, 0, 0},
				"Explicit MicroDVD charset changed accents, literal tags, line breaks, metadata or independent raw frame time at row " + std::to_string(row));
		++row;
	}
}

class WorkerChoiceFailure final : public std::runtime_error {
	public:
	static constexpr char Message[] = "worker-choice-handler-sentinel";
	std::shared_ptr<int const> const identity;
	explicit WorkerChoiceFailure(std::shared_ptr<int const> identity)
		: std::runtime_error(Message), identity(std::move(identity)) {}
};

class ScriptedFpsChoice final : public agi::SingleChoiceInteractionSink {
	public:
	std::optional<int> selection;
	std::vector<agi::SingleChoiceInteractionRequest> requests;
	std::function<void()> before_reply;
	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const& request) override {
		requests.push_back(request);
		if (before_reply)
			before_reply();
		return selection;
	}
};

std::vector<std::string> MatroskaTrackLabels() {
	return {"1 (S_TEXT/ASS jpn): ASS review Ω", "2 (S_TEXT/UTF8 eng): UTF8 notes"};
}

void RequireMatroskaChoice(agi::SingleChoiceInteractionRequest const& request) {
	Require(request.request_id == "track_choice.subtitle" && request.default_choice == 0 && request.choices == MatroskaTrackLabels(),
			"Matroska track choice changed request identity, initial index, codec/language/name labels or order");
}

void RequireMatroskaUtf8(AssFile const& file) {
	std::array<std::string_view, 4> const texts{R"(UTF8 first Ω\N日本語 😀)", "literal braces {x} & café", "مرحبا tail", "Final UTF8 🌏, comma"};
	std::array<int, 4> const starts{125, 2345, 6789, 10013};
	std::array<int, 4> const ends{1875, 4567, 8901, 11237};
	Require(file.Events.size() == texts.size(), "Matroska UTF8 import changed its event inventory");
	std::size_t row = 0;
	for (auto const& line : file.Events) {
		Require(line.Text.get() == texts[row] && line.Start.GetMillisecond() == starts[row] && line.End.GetMillisecond() == ends[row] &&
					!line.Comment && line.Layer == 0 && line.Style.get() == "Default" && line.Actor.get().empty() && line.Effect.get().empty() &&
					line.Margin == std::array<int, 3>{0, 0, 0} && line.ExtradataIds.get().empty(),
				"Matroska UTF8 import changed literal text, exact packet milliseconds or event fields at row " + std::to_string(row));
		++row;
	}
}

void RequireFpsChoices(agi::SingleChoiceInteractionRequest const& request, std::string const& video_label = {}) {
	std::vector<std::string> expected{
		"15.000 FPS", "23.976 FPS (Decimated NTSC)", "24.000 FPS (FILM)", "25.000 FPS (PAL)", "29.970 FPS (NTSC)",
		"30.000 FPS", "50.000 FPS (PAL x2)", "59.940 FPS (NTSC x2)", "60.000 FPS", "119.880 FPS (NTSC x4)", "120.000 FPS"};
	if (!video_label.empty())
		expected.insert(expected.begin(), video_label);
	Require(request.request_id == "subtitle_fps_choice.selection" && request.default_choice == 0 && request.choices == expected,
			"MicroDVD FPS request changed its stable request identity, initial selection or ordered standard/video choices");
}

agi::vfr::Framerate MicroDvdVfrFixture() {
	std::vector<int> times;
	for (int frame = 0; frame <= 101; ++frame)
		times.push_back(frame <= 50 ? frame * 30 : 1500 + (frame - 50) * 60);
	return agi::vfr::Framerate(std::move(times));
}

void RequireBookmark(SubtitleDocument const& document, SubtitleTextSelection expected) {
	auto actual = document.TextSelection();
	Require(actual.insertion_point == expected.insertion_point && actual.selection_start == expected.selection_start && actual.selection_end == expected.selection_end,
			"The shared history restored the wrong text bookmark");
}

class ScriptedDialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path open_path;
	agi::fs::path save_path;
	std::deque<agi::InteractionResult> decisions;
	std::vector<agi::InteractionRequest> interactions;
	int open_requests = 0;
	int save_requests = 0;
	std::string last_open_wildcard;
	std::string last_save_default_filename;

	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		Require(request.must_exist, "The editor allowed selection of a nonexistent input file");
		++open_requests;
		last_open_wildcard = request.wildcard;
		return open_path;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override {
		throw std::runtime_error("The single-document editor requested a multi-open dialog");
	}
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const& request) override {
		Require(request.prompt_overwrite, "SaveAs disabled overwrite confirmation");
		++save_requests;
		last_save_default_filename = request.default_filename;
		return save_path;
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override {
		throw std::runtime_error("The subtitle editor requested a directory dialog");
	}
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(request.buttons == agi::InteractionButtons::YesNoCancel, "The dirty-document guard did not offer Save, Discard and Cancel");
		Require(!decisions.empty(), "The editor displayed an unexpected dirty-document prompt");
		interactions.push_back(request);
		auto result = decisions.front();
		decisions.pop_front();
		return result;
	}
};

class EditorSmoke {
	std::ofstream report{"editor-result.txt"};
	SubtitleDocument ui_document;
	aegisub::gacui::SubtitleLoader loader;
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<aegisub::gacui::EditorWindow> editor;
	std::shared_ptr<ScriptedDialogs> dialogs = std::make_shared<ScriptedDialogs>();
	std::mutex pending_mutex;
	std::condition_variable pending_cv;
	std::deque<agi::dispatch::Thunk> pending;
	std::vector<std::string> errors;
	std::shared_ptr<UiTimerHost> ui_timers;
	std::thread::id gui_thread = std::this_thread::get_id();
	bool dispatch_initialized = false;
	bool completed = false;
	bool picker_pending = false;
	int picker_retries = 0;
	std::string ui_failure;
	bool unicode_color_pending = false;
	std::vector<AssDialogueBase> unicode_override_rows;
	std::string unicode_override_source;

	void Pass(char const *name) {
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	void ReportError(std::exception_ptr const& error) {
		try {
			std::rethrow_exception(error);
		}
		catch (agi::Exception const& exception) {
			errors.push_back(exception.GetMessage());
		}
		catch (std::exception const& exception) {
			errors.emplace_back(exception.what());
		}
	}

	void OpenUnicodeOverrideFixture() {
		WriteStyleOverrideFixture();
		unicode_override_source = ReadBytes("style-toggle.ass");
		std::string const first = R"({\u1}你好 🌏\N日本語, café)";
		unicode_override_source.replace(unicode_override_source.find(first), first.size(), R"({\u1}你😀A日本é🌏 tail)");
		unicode_override_source.replace(unicode_override_source.find("Third row"), std::string("Third row").size(), R"({\fnNoto Sans}é🌏B日本é🌏 tail)");
		unicode_override_source.insert(unicode_override_source.find("ScriptType:"), "Title: Native Unicode overrides\nUnknownField: retained override metadata\n");
		{
			std::ofstream out("native-unicode-overrides.ass", std::ios::binary);
			out << unicode_override_source;
			Require(static_cast<bool>(out), "Could not create the native Unicode override fixture");
		}
		Open("native-unicode-overrides.ass");
		PumpCompletion();
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.left = true;
		click.itemIndex = 0;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		GuiItemMouseEventArgs ctrl_click(editor->GetGrid()->GetBoundsComposition());
		ctrl_click.left = true;
		ctrl_click.itemIndex = 2;
		ctrl_click.ctrl = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(ctrl_click);
		GuiItemMouseEventArgs alt_click(editor->GetGrid()->GetBoundsComposition());
		alt_click.left = true;
		alt_click.itemIndex = 0;
		alt_click.alt = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(alt_click);
		unicode_override_rows.assign(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
	}

	void RequireUnicodeOverrideRows(std::array<std::string, 3> const& text, SubtitleTextSelection selection) {
		Require(ui_document.RowCount() == 3 && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>({0, 2}),
				"The native Unicode override changed the row count, active row or selection");
		Require(ui_document.ReadOnlyFile()->GetScriptInfo("Title") == "Native Unicode overrides" &&
					ui_document.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained override metadata",
				"The native Unicode override changed script metadata");
		std::size_t row = 0;
		for (auto const& line : ui_document.ReadOnlyFile()->Events) {
			AssDialogue expected(unicode_override_rows[row]);
			expected.Text = text[row];
			Require(line.Id == expected.Id && line.GetEntryData() == expected.GetEntryData(),
					"The native Unicode override changed row " + std::to_string(row) + " text, identity or event metadata: " + line.GetEntryData());
			++row;
		}
		RequireBookmark(ui_document, selection);
		auto *body = editor->GetTextEditor();
		Require(FromGac(body->GetText()) == text[0] && body->GetCaretBegin() == TextPos(0, selection.selection_start) && body->GetCaretEnd() == TextPos(0, selection.selection_end),
				"The native Unicode override did not project its exact text and UTF-16 selection to the body");
		Require(ReadBytes("native-unicode-overrides.ass") == unicode_override_source,
				"The native Unicode override implicitly saved its source");
	}

	void ModelEditsAndBookmarks() {
		WriteFixture("model.ass");
		auto original_bytes = ReadBytes("model.ass");
		SubtitleDocument document;
		document.Load("model.ass");
		Require(document.ActiveText() == LongText("Original") && document.ActiveText().size() > 4096,
				"ActiveText truncated the editable document to the visible-grid field limit");
		Require(document.QueryRows(0, 1).rows[0].text.size() <= 4096, "Editing removed the visible-grid bound");
		Require(!document.IsModified() && document.CanSave() && !document.CanUndo() && !document.CanRedo(),
				"A newly loaded editable document did not begin clean");
		auto revision = document.Revision();
		Require(!document.ApplyText(document.ActiveText()) && document.Revision() == revision && !document.CanUndo(),
				"Applying unchanged text created history");
		RequireFailure([&] { document.ApplyText(std::string("bad\0text", 8)); }, "A NUL-containing edit was accepted");
		RequireFailure([&] { document.ApplyText(std::string("\xF0\x28\x8C\x28", 4)); }, "An invalid UTF-8 edit was accepted");
		Require(document.ActiveText() == LongText("Original") && !document.IsModified() && document.Revision() == revision,
				"A rejected edit changed content or history");

		document.SelectMouse(1);
		document.SelectMouse(0, {.ctrl = true});
		SubtitleTextSelection before{.insertion_point = 3, .selection_start = 1, .selection_end = 3};
		SubtitleTextSelection after{.insertion_point = 8, .selection_start = 4, .selection_end = 8};
		Require(document.ApplyText(LongText("Edited"), before, after), "A real Unicode text edit was not committed");
		Require(document.ActiveText() == LongText("Edited") && document.IsModified() && document.CanUndo(),
				"Applying the long edit lost text or dirty state");
		RequireBookmark(document, after);
		Require(ReadBytes("model.ass") == original_bytes, "Apply wrote the source file before Save");
		Require(document.Undo(), "The shared history could not undo the applied edit");
		Require(document.ActiveText() == LongText("Original") && !document.IsModified() && document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>({0, 1}),
				"Undo lost original text, clean checkpoint, or selection");
		RequireBookmark(document, before);
		Require(document.Redo(), "The shared history could not redo the applied edit");
		Require(document.ActiveText() == LongText("Edited") && document.IsModified(), "Redo did not restore the complete edited text");
		RequireBookmark(document, after);

		document.SelectMouse(1);
		document.SetTextSelection({.insertion_point = 6, .selection_start = 2, .selection_end = 6});
		Require(document.Undo(), "Undo after moving selection failed");
		Require(document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>({0, 1}),
				"Undo did not restore the pre-edit selected rows");
		RequireBookmark(document, before);
		Require(document.Redo(), "Redo after moving selection failed");
		Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1},
				"Redo did not restore the latest post-edit selected rows");
		RequireBookmark(document, {.insertion_point = 6, .selection_start = 2, .selection_end = 6});
		Require(ReadBytes("model.ass") == original_bytes, "Undo or Redo wrote the source file before Save");
		document.SelectMouse(0);
		document.SaveAs("model-saved.ass");
		Require(document.Path() == agi::fs::path("model-saved.ass") && !document.IsModified(),
				"SaveAs did not publish its path and clean checkpoint");
		SubtitleDocument reopened;
		reopened.Load("model-saved.ass");
		Require(reopened.ActiveText() == LongText("Edited") && !reopened.IsModified(), "Save/reload truncated or changed Unicode text");
		Require(ReadBytes("model.ass") == original_bytes, "SaveAs modified the original source file");
		Pass("ModelFullTextApplyUndoRedoRestoresBookmarksWithoutImplicitSave");
	}

	void SavedMetadataAndFailureInvariants() {
		auto saved = ReadAssFileForCore("model-saved.ass", "UTF-8");
		Require(saved.GetScriptInfo("Title") == "Editable 字幕 fixture" && saved.GetScriptInfo("UnknownField") == "retained value" && saved.GetScriptInfo("WrapStyle") == "2",
				"Saving the edit lost known or unknown script metadata");
		Require(saved.Properties.audio_file == "audio.wav" && saved.Properties.video_file == "video.mkv" && saved.Properties.scroll_position == 7 && saved.Properties.active_row == 1,
				"Saving the edit lost project metadata or UI state");
		Require(saved.Extradata.size() == 1 && saved.Extradata[0].id == 0 && saved.Extradata[0].key == "editor.key" && saved.Extradata[0].value == "payload",
				"Saving the edit lost extradata values");
		auto const& first = saved.Events.front();
		Require(first.ExtradataIds.get() == std::vector<std::uint32_t>{0} && first.Text.get() == LongText("Edited") && first.Layer == 3 && first.Start == 1230 && first.End == 4560 && first.Actor == "語り手",
				"Saving text changed event metadata or extradata references");
		Require(saved.Events.back().Comment && saved.Events.back().Text.get() == "Unchanged comment",
				"Saving the active line changed an unrelated comment");
		Require(saved.Styles.front().font == "Arial" && saved.Styles.front().fontsize == 27 && saved.Styles.front().Margin == std::array<int, 3>{11, 22, 33},
				"Saving text changed style metadata");
		Pass("ModelSavePreservesMetadataExtradataAndUnrelatedRows");

		SubtitleDocument document;
		document.Load("model-saved.ass");
		document.ApplyText("Unsaved failure sentinel");
		auto revision = document.Revision();
		auto saved_bytes = ReadBytes("model-saved.ass");
		std::filesystem::create_directory("blocked.ass");
		for (auto const *target : {"blocked.ass", "unsupported.ssa"}) {
			RequireFailure([&] { document.SaveAs(target); }, "Invalid save target unexpectedly succeeded");
			Require(document.Path() == agi::fs::path("model-saved.ass") && document.IsModified() && document.CanUndo() && document.ActiveText() == "Unsaved failure sentinel" && document.Revision() == revision,
					"Failed SaveAs changed path, dirty state, history, or document");
			Require(ReadBytes("model-saved.ass") == saved_bytes, "Failed SaveAs changed the previously saved file");
		}
		Pass("ModelFailedSaveRetainsPathDirtyHistoryAndSourceBytes");
	}

	void BranchingAndExternalChanges() {
		SubtitleDocument document;
		document.Load("model-saved.ass");
		Require(document.ApplyText("Saved branch"), "The branch checkpoint edit was ignored");
		document.Save();
		auto revision = document.Revision();
		Require(!document.IsModified() && document.CanUndo(), "Save did not mark the history checkpoint clean");
		Require(document.Undo() && document.IsModified(), "Undo across the saved checkpoint did not become dirty");
		Require(document.ApplyText("Divergent branch") && document.IsModified() && !document.CanRedo() && document.Revision() > revision,
				"Save -> Undo -> Edit reused the saved revision or retained redo");
		Require(ReadAssFileForCore("model-saved.ass", "UTF-8").Events.front().Text.get() == "Saved branch",
				"Branching history wrote to disk without Save");
		Pass("ModelSaveUndoEditKeepsDistinctDirtyHistoryBranch");

		for (bool remove_source : {false, true}) {
			WriteFixture("external.ass");
			SubtitleDocument guarded;
			guarded.Load("external.ass");
			guarded.ApplyText("Keep this unsaved edit");
			if (remove_source) {
				Require(std::filesystem::remove("external.ass"), "Could not remove the test-owned external-change fixture");
			}
			else {
				std::ofstream("external.ass", std::ios::binary) << "Externally changed bytes\n";
			}
			auto guarded_revision = guarded.Revision();
			RequireFailure([&] { guarded.Save(); }, "Save silently overwrote an externally changed or deleted source");
			Require(guarded.Path() == agi::fs::path("external.ass") && guarded.IsModified() && guarded.ActiveText() == "Keep this unsaved edit" && guarded.Revision() == guarded_revision,
					"External-change rejection lost the unsaved editor state");
			if (remove_source) {
				Require(!std::filesystem::exists("external.ass"), "Rejected Save recreated a deleted source");
			}
			else {
				Require(ReadBytes("external.ass") == "Externally changed bytes\n", "Rejected Save overwrote external changes");
			}
		}
		Pass("ModelSaveRejectsExternalChangesWithoutLosingEdits");
	}

	void ModelLineBreaksAndEmptyDocument() {
		SubtitleDocument document;
		document.Load("unicode.ass");
		auto original = document.ActiveText();
		Require(document.ApplyText("first\r\nsecond\rthird\nfourth"), "A multiline edit was ignored");
		Require(document.ActiveText() == R"(first\Nsecond\Nthird\Nfourth)", "Mixed native line breaks were not normalized to ASS escapes");
		Require(document.Undo() && document.ActiveText() == original, "Undo did not restore text before line-break normalization");
		document.Load("empty.ass");
		Require(!document.ApplyText("Do not synthesize a line") && document.RowCount() == 0 && !document.IsModified() && !document.CanUndo(),
				"Applying text to an empty document synthesized an event or history");
		Require(!document.UpdateText("Do not synthesize a line", {}, {}), "Live text synthesized a row in an empty document");
		document.Load("model.ass");
		document.SelectMouse(1, {.ctrl = true});
		auto before = document.QueryRows(0, 2);
		Require(document.UpdateText("Live", {}, {.insertion_point = 4, .selection_start = 4, .selection_end = 4}) &&
					document.UpdateText("Live text", {.insertion_point = 4, .selection_start = 4, .selection_end = 4}, {.insertion_point = 9, .selection_start = 9, .selection_end = 9}),
				"Live model editing ignored changed text");
		auto rows = document.QueryRows(0, 2).rows;
		Require(rows[0].text == "Live text" && rows[1].text == "Live text", "Live body did not update every selected row");
		Require(document.Undo() && document.QueryRows(0, 2).rows[0].text == before.rows[0].text && document.QueryRows(0, 2).rows[1].text == before.rows[1].text && !document.CanUndo(), "Selected-row typing did not coalesce into one reversible transaction");
		Require(document.Redo() && document.ActiveText() == "Live text", "Selected-row live text Redo lost the body");
		document.SelectMouse(0);
		Require(document.UpdateText("Separate row edit", {}, {}) && document.Undo() && document.ActiveText() == "Live text", "Changing row selection failed to split live history transactions");
		SubtitleDocument saved_history;
		saved_history.Load("model.ass");
		saved_history.UpdateText("Saved typing", {}, {});
		saved_history.UpdateText("Saved typing run", {}, {});
		saved_history.SaveAs("live-saved.ass");
		saved_history.UpdateText("Unsaved next run", {}, {});
		Require(saved_history.Undo() && saved_history.ActiveText() == "Saved typing run" && !saved_history.IsModified(), "Undo after saving an amended typing run lost the clean checkpoint");
		auto const valid_range = saved_history.TimingRange(0);
		auto const valid_revision = saved_history.Revision();
		RequireFailure([&] { saved_history.ApplyTiming(std::vector<aegisub::gacui::SubtitleTimingEdit>{{.row = 0, .start_ms = 300, .end_ms = 700}, {.row = 99, .start_ms = 0, .end_ms = 1}}); }, "Batch timing accepted an absent row");
		RequireFailure([&] { saved_history.ApplyTiming(std::vector<aegisub::gacui::SubtitleTimingEdit>{{.row = 0, .start_ms = 300, .end_ms = 700}, {.row = 0, .start_ms = 0, .end_ms = 1}}); }, "Batch timing accepted a duplicate row");
		Require(saved_history.TimingRange(0) == valid_range && saved_history.Revision() == valid_revision && !saved_history.IsModified(), "Invalid timing batch partially mutated content/history");
		Pass("ModelNormalizesLineBreaksWithoutEditingEmptyDocuments");
	}

	void ModelSsaRequiresAssSaveAs() {
		{
			std::ofstream legacy("legacy.ssa", std::ios::binary);
			legacy << R"([Script Info]
ScriptType: v4.00
Title: Legacy SSA fixture
[V4 Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, TertiaryColour, BackColour, Bold, Italic, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, AlphaLevel, Encoding
Style: Default,Arial,27,16777215,255,0,0,0,0,1,2,1,2,11,22,33,0,1
[Events]
Format: Marked, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: Marked=0,0:00:01.23,0:00:04.56,Default,,0011,0022,0033,,Legacy 字幕
)";
			Require(static_cast<bool>(legacy), "Could not create the legacy SSA artifact");
		}
		auto original = ReadBytes("legacy.ssa");
		SubtitleDocument document;
		document.Load("legacy.ssa");
		Require(!document.CanSave() && document.ActiveText() == "Legacy 字幕" && document.QueryRows(0, 1).rows.front().layer == 0,
				"Legacy SSA parsing failed or allowed in-place ASS output");
		document.ApplyText("Converted SSA text 🌏");
		auto revision = document.Revision();
		RequireFailure([&] { document.Save(); }, "Save overwrote an SSA input without SaveAs");
		Require(document.Path() == agi::fs::path("legacy.ssa") && document.IsModified() && document.Revision() == revision && ReadBytes("legacy.ssa") == original,
				"Rejected in-place SSA Save changed the source or editor state");
		document.SaveAs("legacy-converted.ass");
		Require(document.Path() == agi::fs::path("legacy-converted.ass") && document.CanSave() && !document.IsModified() && ReadAssFileForCore("legacy-converted.ass", "UTF-8").Events.front().Text.get() == "Converted SSA text 🌏" && ReadBytes("legacy.ssa") == original,
				"SSA SaveAs failed to preserve text or changed the original source");
		auto converted = ReadAssFileForCore("legacy-converted.ass", "UTF-8");
		Require(converted.GetScriptInfo("ScriptType") == "v4.00+" && converted.Styles.front().font == "Arial" && converted.Styles.front().fontsize == 27 && converted.Styles.front().Margin == std::array<int, 3>{11, 22, 33},
				"SSA SaveAs did not produce ASS while preserving legacy style fields");
		Pass("ModelSsaRequiresExplicitAssSaveAs");
	}

	void ModelTtxtVersionsDecodeXmlAndRequireExplicitAssSaveAs() {
		for (bool version11 : {false, true}) {
			auto const path = agi::fs::path(version11 ? "ttxt-model-v11.ttxt" : "ttxt-model-v10.ttxt");
			WriteTtxtFixture(path, version11);
			auto const bytes = ReadBytes(path);
			SubtitleDocument document;
			document.Load(path);
			RequireTtxtRows(*document.ReadOnlyFile());
			Require(document.Path() == path && !document.CanSave() && !document.IsModified() && !document.CanUndo() && !document.CanRedo() &&
						document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0},
					"Imported TTXT did not start clean with an explicit conversion-only save boundary");
			document.SelectMouse(1);
			Require(document.ApplyText("Converted TTXT Ω😀"), "Imported TTXT did not accept an owned text edit");
			auto const revision = document.Revision();
			RequireFailure([&] { document.Save(); }, "In-place Save overwrote a TTXT source");
			Require(document.Path() == path && document.Revision() == revision && document.IsModified() && document.CanUndo() &&
						document.ActiveText() == "Converted TTXT Ω😀" && ReadBytes(path) == bytes,
					"Rejected TTXT Save changed source identity, content or history");
			auto converted_path = path;
			converted_path.replace_extension(".ass");
			document.SaveAs(converted_path);
			auto saved = ReadAssFileForCore(converted_path, "UTF-8");
			Require(saved.Events.size() == 3 && !saved.Styles.empty() && saved.Styles.front().GetEntryData() == document.ReadOnlyFile()->Styles.front().GetEntryData(),
					"TTXT conversion lost default style or sample inventory");
			auto expected = document.ReadOnlyFile()->Events.begin();
			for (auto const& line : saved.Events) {
				Require(line.GetEntryData() == expected->GetEntryData(), "TTXT ASS conversion changed an event field or order");
				++expected;
			}
			Require(document.Path() == converted_path && document.CanSave() && !document.IsModified() && ReadBytes(path) == bytes,
					"TTXT conversion did not publish the ASS checkpoint while keeping XML bytes unchanged");
		}
		{
			std::ofstream empty("ttxt-empty-stream.ttxt", std::ios::binary);
			empty << "<TextStream version=\"1.1\"><TextStreamHeader/></TextStream>";
			Require(static_cast<bool>(empty), "Could not create the empty TTXT stream");
		}
		SubtitleDocument empty;
		empty.Load("ttxt-empty-stream.ttxt");
		Require(empty.RowCount() == 1 && empty.ActiveText().empty() && empty.ActiveLine()->Start == 0 && empty.ActiveLine()->End == 5000 &&
					!empty.CanSave() && !empty.IsModified() && !empty.CanUndo(),
				"Empty TTXT stream did not adopt the shared reader's one default dialogue");
		SubtitleDocument retained;
		retained.Load("ttxt-model-v10.ass");
		retained.ApplyText("Retained across invalid XML Ω😀");
		auto const revision = retained.Revision();
		auto const original = ReadBytes("ttxt-model-v10.ass");
		std::array<std::string_view, 3> const invalid{"<TextStream version=", "<Other version=\"1.1\"/>", "<TextStream version=\"9.0\"/>"};
		for (std::size_t index = 0; index < invalid.size(); ++index) {
			auto const path = "ttxt-invalid-" + std::to_string(index) + ".ttxt";
			{
				std::ofstream out(path, std::ios::binary);
				out << invalid[index];
				Require(static_cast<bool>(out), "Could not create an invalid TTXT partition");
			}
			RequireFailure([&] { retained.Load(path); }, "Invalid TTXT XML, root or version was accepted");
			Require(retained.Path() == "ttxt-model-v10.ass" && retained.Revision() == revision && retained.IsModified() && retained.CanUndo() &&
						retained.ActiveText() == "Retained across invalid XML Ω😀" && retained.RowCount() == 3 && ReadBytes("ttxt-model-v10.ass") == original,
					"Rejected TTXT changed the existing model or its source");
		}
		Pass("ModelTtxtVersionsDecodeXmlAndRequireExplicitAssSaveAs");
	}

	void ModelTxtImportRequiresExplicitAssSaveAs() {
		agi::Options options("txt-model-options.json", TxtOptionsDefaults, agi::Options::FLUSH_SKIP);
		auto *previous_options = std::exchange(config::opt, &options);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; });
		OPT_SET("Tool/Import/Text/Actor Separator")->SetString("=");
		OPT_SET("Tool/Import/Text/Comment Starter")->SetString("//");
		OPT_SET("Tool/Import/Text/Include Blank")->SetBool(true);
		WriteTxtFixture("txt-model.txt");
		auto const bytes = ReadBytes("txt-model.txt");
		SubtitleDocument document;
		document.Load("txt-model.txt");
		RequireTxtRows(*document.ReadOnlyFile(), true);
		Require(document.Path() == "txt-model.txt" && !document.CanSave() && !document.IsModified() && !document.CanUndo() && !document.CanRedo() &&
					document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0},
				"TXT import did not establish a clean conversion-only document");
		document.SelectMouse(7);
		Require(document.ApplyText("Converted TXT Ω😀"), "TXT import rejected an owned edit");
		auto const revision = document.Revision();
		RequireFailure([&] { document.Save(); }, "Save overwrote a TXT source instead of requiring ASS conversion");
		Require(document.Path() == "txt-model.txt" && document.Revision() == revision && document.IsModified() && document.CanUndo() &&
					document.ActiveText() == "Converted TXT Ω😀" && ReadBytes("txt-model.txt") == bytes,
				"Rejected TXT Save changed its document, history or original bytes");
		document.SaveAs("txt-model-converted.ass");
		auto saved = ReadAssFileForCore("txt-model-converted.ass", "UTF-8");
		Require(saved.Events.size() == 8 && document.Path() == "txt-model-converted.ass" && document.CanSave() && !document.IsModified() &&
					saved.Styles.front().GetEntryData() == document.ReadOnlyFile()->Styles.front().GetEntryData() && ReadBytes("txt-model.txt") == bytes,
				"TXT conversion lost styles, source bytes or its ASS saved checkpoint");
		std::vector<AssDialogue> const expected(document.ReadOnlyFile()->Events.begin(), document.ReadOnlyFile()->Events.end());
		RequireAssConversionEventBytes("txt-model-converted.ass", expected);
		Pass("ModelTxtImportRequiresExplicitAssSaveAs");
	}

	void ModelTxtSnapshotOwnsDefaultsAndCatalogAcrossReaderReuse() {
		agi::Options options("txt-snapshot-options.json", TxtOptionsDefaults, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "txt-snapshot-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] {
			config::opt = previous_options;
			config::path = previous_paths;
		});
		AssStyleStorage catalog;
		catalog.LoadCatalog("TxtSnapshot");
		catalog.clear();
		auto style = std::make_unique<AssStyle>();
		style->font = "Snapshot Sans";
		style->fontsize = 37;
		style->Margin = {13, 24, 35};
		style->UpdateData();
		catalog.push_back(std::move(style));
		catalog.Save();
		OPT_SET("Tool/Import/Text/Actor Separator")->SetString("=");
		OPT_SET("Tool/Import/Text/Comment Starter")->SetString("//");
		OPT_SET("Tool/Import/Text/Include Blank")->SetBool(true);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(901);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(507);
		OPT_SET("Subtitle Format/TXT/Default Style Catalog")->SetString("TxtSnapshot");
		WriteTxtFixture("txt-snapshot.txt");
		auto const bytes = ReadBytes("txt-snapshot.txt");
		auto const snapshot = CaptureTXTImportSettings();
		OPT_SET("Tool/Import/Text/Actor Separator")->SetString(":");
		OPT_SET("Tool/Import/Text/Comment Starter")->SetString("#");
		OPT_SET("Tool/Import/Text/Include Blank")->SetBool(false);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(1600);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(900);
		OPT_SET("Subtitle Format/TXT/Default Style Catalog")->SetString("");
		catalog[0]->font = "Changed Sans";
		catalog[0]->fontsize = 99;
		catalog[0]->UpdateData();
		catalog.Save();
		auto require_defaults = [&](AssFile const& file) {
			Require(file.GetScriptInfo("PlayResX") == "901" && file.GetScriptInfo("PlayResY") == "507" && file.Styles.size() == 1 &&
						file.Styles.front().font == "Snapshot Sans" && file.Styles.front().fontsize == 37 &&
						file.Styles.front().Margin == std::array<int, 3>{13, 24, 35},
					"TXT import re-read global resolution, catalog selection or catalog contents after capture");
		};
		TXTSubtitleFormat reader;
		AssFile imported;
		reader.ReadFile(&imported, "txt-snapshot.txt", "UTF-8", snapshot);
		RequireTxtRows(imported, true);
		require_defaults(imported);
		imported.Events.front().Text = "Stale imported event";
		imported.Styles.front().fontsize = 10;
		imported.SetScriptInfo("PlayResX", "10");
		reader.ReadFile(&imported, "txt-snapshot.txt", "UTF-8", snapshot);
		RequireTxtRows(imported, true);
		require_defaults(imported);
		SubtitleDocument first, replacement;
		first.Load("txt-snapshot.txt", "UTF-8", {}, {.text = snapshot});
		Require(first.ApplyText("Owned edit outside import snapshot"), "TXT snapshot document rejected its owned edit");
		replacement.Load("txt-snapshot.txt", "UTF-8", {}, {.text = snapshot});
		RequireTxtRows(*replacement.ReadOnlyFile(), true);
		require_defaults(*replacement.ReadOnlyFile());
		Require(snapshot.initial_file.Events.empty() && snapshot.initial_file.Styles.front().fontsize == 37 && ReadBytes("txt-snapshot.txt") == bytes &&
					first.ActiveText() == "Owned edit outside import snapshot" && first.CanUndo() && !replacement.CanUndo() && !replacement.IsModified(),
				"TXT snapshot reuse aliased another document, carried old events or changed source bytes");
		Pass("ModelTxtSnapshotOwnsDefaultsAndCatalogAcrossReaderReuse");

		OPT_SET("Tool/Import/Text/Actor Separator")->SetString("");
		OPT_SET("Tool/Import/Text/Comment Starter")->SetString("");
		auto const literal_settings = CaptureTXTImportSettings();
		{
			std::ofstream out("txt-literal.txt", std::ios::binary);
			out << "Actor:  literal Ω😀\n# comment = literal\n\n \t\ncontinued";
			Require(static_cast<bool>(out), "Could not create the empty-separator TXT artifact");
		}
		reader.ReadFile(&imported, "txt-literal.txt", "UTF-8", literal_settings);
		std::array<std::string_view, 4> const literal_text{"Actor:  literal Ω😀", "# comment = literal", "", "continued"};
		Require(imported.Events.size() == literal_text.size(), "Empty TXT settings did not skip only truly empty source lines");
		std::size_t row = 0;
		for (auto const& line : imported.Events) {
			Require(line.Text.get() == literal_text[row] && line.Actor.get().empty() && line.Comment == (row == 2),
					"Empty TXT separators still parsed actor/comment prefixes or changed whitespace-only comments");
			++row;
		}
		{
			std::ofstream out("txt-empty.txt", std::ios::binary);
			Require(static_cast<bool>(out), "Could not create the empty TXT artifact");
		}
		replacement.Load("txt-empty.txt", "UTF-8", {}, {.text = literal_settings});
		Require(replacement.Path() == "txt-empty.txt" && replacement.RowCount() == 0 && replacement.ActiveRow() == -1 &&
					replacement.SelectedRows().empty() && !replacement.CanSave() && !replacement.CanUndo() && !replacement.CanRedo() &&
					!replacement.IsModified() && replacement.ReadOnlyFile()->GetScriptInfo("PlayResX") == "1600" &&
					first.ActiveText() == "Owned edit outside import snapshot",
				"Accepted empty TXT failed to replace rows with a clean conversion-only empty owner");
		Pass("ModelTxtEmptySettingsAndEmptyFilePreserveImportContract");
	}

	void ModelMicroDvdHeaderImportRequiresExplicitAssSaveAs() {
		WriteMicroDvdFixture("microdvd-model.sub");
		auto const bytes = ReadBytes("microdvd-model.sub");
		SubtitleDocument document;
		document.Load("microdvd-model.sub");
		RequireMicroDvdRows(*document.ReadOnlyFile(), {980, 1980, 2980}, {1980, 2980, 3980});
		Require(document.Path() == "microdvd-model.sub" && !document.CanSave() && !document.IsModified() && !document.CanUndo() && !document.CanRedo() &&
					document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0},
				"MicroDVD header import did not establish a clean conversion-only document");
		document.SelectMouse(1);
		Require(document.ApplyText("Converted MicroDVD Ω😀"), "MicroDVD import rejected an owned edit");
		auto const revision = document.Revision();
		RequireFailure([&] { document.Save(); }, "Save overwrote a MicroDVD source instead of requiring ASS conversion");
		Require(document.Path() == "microdvd-model.sub" && document.Revision() == revision && document.IsModified() && document.CanUndo() &&
					document.ActiveText() == "Converted MicroDVD Ω😀" && ReadBytes("microdvd-model.sub") == bytes,
				"Rejected MicroDVD Save changed its owner, history or source bytes");
		std::vector<AssDialogue> const expected(document.ReadOnlyFile()->Events.begin(), document.ReadOnlyFile()->Events.end());
		document.SaveAs("microdvd-model-converted.ass");
		auto saved = ReadAssFileForCore("microdvd-model-converted.ass", "UTF-8");
		Require(saved.Events.size() == 3 && document.Path() == "microdvd-model-converted.ass" && document.CanSave() && !document.IsModified() &&
					saved.Styles.front().GetEntryData() == document.ReadOnlyFile()->Styles.front().GetEntryData() && ReadBytes("microdvd-model.sub") == bytes,
				"MicroDVD conversion changed its initial styles, original source or ASS checkpoint");
		RequireAssConversionEventBytes("microdvd-model-converted.ass", expected);
		Pass("ModelMicroDvdHeaderImportRequiresExplicitAssSaveAs");
	}

	void ModelMatroskaEmbeddedAssRequiresExplicitAssSaveAs() {
		agi::Options options("matroska-model-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "matroska-model-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		auto const path = agi::fs::path("subtitle-intake/single-ass.mks");
		auto const bytes = ReadBytes(path);
		SubtitleDocument document;
		document.Load(path);
		RequireMatroskaAss(*document.ReadOnlyFile());
		Require(document.Path() == path && !document.CanSave() && !document.IsModified() && !document.CanUndo() && !document.CanRedo() &&
					document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0},
				"Matroska import did not establish a clean conversion-only owner");
		document.SelectMouse(1);
		Require(document.ApplyText("Converted Matroska Ω😀"), "Matroska import rejected an owned edit");
		auto const revision = document.Revision();
		RequireFailure([&] { document.Save(); }, "Save overwrote a Matroska source instead of requiring explicit ASS conversion");
		Require(document.Path() == path && document.Revision() == revision && document.IsModified() && document.CanUndo() &&
					document.ActiveText() == "Converted Matroska Ω😀" && ReadBytes(path) == bytes,
				"Rejected Matroska Save changed the source, history or document");
		std::vector<AssDialogue> const expected(document.ReadOnlyFile()->Events.begin(), document.ReadOnlyFile()->Events.end());
		document.SaveAs("matroska-model-converted.ass");
		auto saved = ReadAssFileForCore("matroska-model-converted.ass", "UTF-8");
		Require(saved.Events.size() == 4 && saved.Styles.size() == 2 && saved.Extradata.size() == 1 &&
					saved.GetScriptInfo("UnknownField") == "retained embedded metadata" && document.Path() == "matroska-model-converted.ass" &&
					document.CanSave() && !document.IsModified() && ReadBytes(path) == bytes,
				"Matroska ASS conversion changed metadata, source bytes or its saved checkpoint");
		RequireAssConversionEventBytes("matroska-model-converted.ass", expected);
		Pass("ModelMatroskaEmbeddedAssRequiresExplicitAssSaveAs");
	}

	void ModelMatroskaTrackChoicesAndSingletonAliases() {
		agi::Options options("matroska-choice-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "matroska-choice-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(false);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(640);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(480);
		auto const snapshot = CaptureMKVImportSettings();
		auto choice = std::make_shared<ScriptedFpsChoice>();
		MKVSubtitleFormat reader;
		AssFile imported;
		choice->selection = 0;
		reader.ReadFile(&imported, "subtitle-intake/multi-ass-utf8.mkv", "UTF-8", snapshot, choice);
		Require(choice->requests.size() == 1, "Multi-track Matroska did not request exactly one track selection");
		RequireMatroskaChoice(choice->requests.back());
		RequireMatroskaAss(imported);
		choice->selection = 1;
		reader.ReadFile(&imported, "subtitle-intake/multi-ass-utf8.mkv", "UTF-8", snapshot, choice);
		Require(choice->requests.size() == 2, "Second Matroska selection reused a stale track instead of asking again");
		RequireMatroskaChoice(choice->requests.back());
		RequireMatroskaUtf8(imported);
		Require(imported.GetScriptInfo("PlayResX") == "640" && imported.GetScriptInfo("PlayResY") == "480" && imported.Styles.size() == 1 &&
					imported.Styles.front().name == "Default" && imported.Styles.front().font == "Arial" && imported.Styles.front().fontsize == 48 &&
					imported.Extradata.empty() && imported.GetScriptInfo("UnknownField").empty(),
				"Matroska UTF8 reused the previous ASS header or lost its own initial defaults");
		for (auto const *path : {"subtitle-intake/single-ass.mks", "subtitle-intake/single-utf8.mks", "subtitle-intake/single-utf8.mkv", "subtitle-intake/single-utf8.mka"}) {
			SubtitleDocument document;
			document.Load(path, "UTF-8", {}, {.matroska = snapshot}, choice);
			if (std::string_view(path).find("single-ass") != std::string_view::npos)
				RequireMatroskaAss(*document.ReadOnlyFile());
			else
				RequireMatroskaUtf8(*document.ReadOnlyFile());
			Require(document.Path() == path && !document.CanSave() && !document.IsModified() && !document.CanUndo() && !document.CanRedo(),
					"A Matroska extension alias lost its conversion-only clean document contract");
		}
		Require(choice->requests.size() == 2, "A singleton Matroska track unnecessarily displayed a chooser");
		Pass("ModelMatroskaOrderedTrackChoiceAndSingleTrackAliasesUseLiteralContent");
	}

	void ModelMatroskaCancelledInvalidAndUnreadableInputsPreserveOwner() {
		agi::Options options("matroska-invalid-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "matroska-invalid-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		auto const snapshot = CaptureMKVImportSettings();
		auto choice = std::make_shared<ScriptedFpsChoice>();
		WriteFixture("matroska-retained.ass");
		SubtitleDocument retained;
		retained.Load("matroska-retained.ass");
		retained.SelectMouse(1);
		Require(retained.ApplyText("Matroska retained dirty owner Ω😀"), "Could not prepare retained Matroska document");
		retained.SetTextSelection({.insertion_point = 7, .selection_start = 2, .selection_end = 7});
		auto const revision = retained.Revision(), committed = retained.CommittedRevision();
		auto const id = retained.ActiveLine()->Id;
		auto const bookmark = retained.TextSelection();
		auto const original = retained.ActiveLine()->GetEntryData();
		auto const bytes = ReadBytes("subtitle-intake/multi-ass-utf8.mkv");
		auto unchanged = [&] {
			Require(retained.Path() == "matroska-retained.ass" && retained.Revision() == revision && retained.CommittedRevision() == committed &&
						retained.ActiveRow() == 1 && retained.SelectedRows() == std::vector<int>{1} && retained.ActiveLine()->Id == id &&
						retained.ActiveLine()->GetEntryData() == original && retained.IsModified() && retained.CanUndo() && !retained.CanRedo() &&
						ReadBytes("subtitle-intake/multi-ass-utf8.mkv") == bytes,
					"Cancelled or unreadable Matroska input changed the retained owner, history, row identity or source");
			RequireBookmark(retained, bookmark);
		};
		for (auto selection : {std::optional<int>{}, std::optional<int>{-1}, std::optional<int>{2}}) {
			choice->selection = selection;
			bool cancelled = false;
			try {
				retained.Load("subtitle-intake/multi-ass-utf8.mkv", "UTF-8", {}, {.matroska = snapshot}, choice);
			}
			catch (agi::UserCancelException const&) {
				cancelled = true;
			}
			Require(cancelled, "Cancelled or invalid Matroska choice became a successful empty document");
			unchanged();
		}
		Require(choice->requests.size() == 3, "Matroska cancel/invalid partitions did not reach their actual track-choice boundary");
		for (auto const *path : {"subtitle-intake/no-text.mka", "subtitle-intake/corrupt.mks"}) {
			RequireFailure([&] { retained.Load(path, "UTF-8", {}, {.matroska = snapshot}, choice); }, "Unreadable or no-text Matroska was accepted");
			unchanged();
		}
		Require(choice->requests.size() == 3, "No-text or corrupt Matroska unnecessarily requested a track selection");
		Pass("ModelMatroskaCancelledInvalidNoTextAndCorruptInputsNeverAdoptEmptyOwner");
	}

	void ModelMatroskaUtf8SnapshotOwnsCatalogAcrossChoiceAndReuse() {
		agi::Options options("matroska-snapshot-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "matroska-snapshot-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		AssStyleStorage catalog;
		catalog.LoadCatalog("MatroskaSnapshot");
		catalog.clear();
		auto style = std::make_unique<AssStyle>();
		style->font = "Matroska Snapshot Sans";
		style->fontsize = 37;
		style->Margin = {13, 24, 35};
		style->UpdateData();
		catalog.push_back(std::move(style));
		catalog.Save();
		OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(false);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(901);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(507);
		OPT_SET("Subtitle Format/SRT/Default Style Catalog")->SetString("MatroskaSnapshot");
		auto const snapshot = CaptureMKVImportSettings();
		auto choice = std::make_shared<ScriptedFpsChoice>();
		choice->selection = 1;
		choice->before_reply = [&] {
			OPT_SET("Subtitle/Default Resolution/Width")->SetInt(1600);
			OPT_SET("Subtitle/Default Resolution/Height")->SetInt(900);
			OPT_SET("Subtitle Format/SRT/Default Style Catalog")->SetString("");
			catalog[0]->font = "Changed Matroska Sans";
			catalog[0]->fontsize = 99;
			catalog[0]->UpdateData();
			catalog.Save();
		};
		auto require_defaults = [&](AssFile const& file) {
			Require(file.GetScriptInfo("PlayResX") == "901" && file.GetScriptInfo("PlayResY") == "507" && file.Styles.size() == 1 &&
						file.Styles.front().font == "Matroska Snapshot Sans" && file.Styles.front().fontsize == 37 &&
						file.Styles.front().Margin == std::array<int, 3>{13, 24, 35},
					"Matroska UTF8 re-read resolution, catalog selection or actual catalog contents after its owner captured the seed");
		};
		MKVSubtitleFormat reader;
		AssFile imported;
		for (int reuse = 0; reuse < 2; ++reuse) {
			reader.ReadFile(&imported, "subtitle-intake/multi-ass-utf8.mkv", "UTF-8", snapshot, choice);
			RequireMatroskaUtf8(imported);
			require_defaults(imported);
			imported.Events.front().Text = "Stale extraction row";
			imported.Styles.front().fontsize = 10;
		}
		SubtitleDocument first, second;
		first.Load("subtitle-intake/single-utf8.mka", "UTF-8", {}, {.matroska = snapshot}, choice);
		Require(first.ApplyText("Independent Matroska owner edit"), "Matroska snapshot owner rejected a live edit");
		second.Load("subtitle-intake/single-utf8.mkv", "UTF-8", {}, {.matroska = snapshot}, choice);
		RequireMatroskaUtf8(*second.ReadOnlyFile());
		require_defaults(*second.ReadOnlyFile());
		choice->selection = 0;
		AssFile embedded;
		reader.ReadFile(&embedded, "subtitle-intake/multi-ass-utf8.mkv", "UTF-8", snapshot, choice);
		RequireMatroskaAss(embedded);
		Require(snapshot.utf8_initial_file.Events.empty() && snapshot.utf8_initial_file.Styles.front().fontsize == 37 && first.CanUndo() &&
					first.ActiveText() == "Independent Matroska owner edit" && !second.CanUndo() && !second.IsModified() && choice->requests.size() == 3,
				"Matroska snapshot reuse aliased owner edits, retained stale events or overrode embedded ASS header data");
		Pass("ModelMatroskaUtf8SnapshotOwnsResolutionAndCatalogContentsAcrossChoiceAndReuse");
	}

	void ModelCharsetExplicitDecodeAndConversionPreserveLiteralContent() {
		agi::Options options("charset-model-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "charset-model-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		for (auto const *extension : {"ass", "ssa", "srt"}) {
			bool const srt = std::string_view(extension) == "srt", ssa = std::string_view(extension) == "ssa";
			auto const path = agi::fs::path(srt ? "charset-intake/utf16le-no-bom.srt" : "charset-intake/legacy-windows1252." + std::string(extension));
			auto const bytes = ReadBytes(path);
			SubtitleDocument document;
			document.Load(path, srt ? "Unicode (UTF-16LE)" : "Western (Windows-1252)");
			if (srt)
				RequireCharsetSrt(*document.ReadOnlyFile());
			else
				RequireCharsetAss(*document.ReadOnlyFile(), ssa);
			Require(document.Path() == path && document.CanSave() == !ssa && !document.IsModified() && !document.CanUndo() &&
						!document.CanRedo() && document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0},
					"Explicit decoding changed the source format's normal clean/save contract");
			std::vector<AssDialogue> const expected(document.ReadOnlyFile()->Events.begin(), document.ReadOnlyFile()->Events.end());
			auto const output = "charset-model-" + std::string(extension) + "-converted.ass";
			document.SaveAs(output);
			RequireAssConversionEventBytes(output, expected);
			auto saved = ReadAssFileForCore(output, "UTF-8");
			Require(saved.Events.size() == 4 && saved.Styles.size() == document.ReadOnlyFile()->Styles.size() &&
						saved.Extradata.size() == document.ReadOnlyFile()->Extradata.size() && document.Path() == output && document.CanSave() &&
						!document.IsModified() && ReadBytes(path) == bytes,
					"Explicit charset ASS conversion lost inventory, changed original bytes or failed its checkpoint");
			if (!srt)
				RequireCharsetAss(saved, ssa);
		}
		SubtitleDocument retained;
		retained.Load("charset-intake/source.ass");
		Require(retained.ApplyText("Charset retained edit Ω😀"), "Could not prepare a retained charset owner");
		auto const revision = retained.Revision();
		auto const id = retained.ActiveLine()->Id;
		bool bad_input = false;
		try {
			retained.Load("charset-intake/legacy-windows1252.ass", "English (US-ASCII)");
		}
		catch (agi::charset::BadInput const&) {
			bad_input = true;
		}
		Require(bad_input && retained.Path() == "charset-intake/source.ass" && retained.Revision() == revision && retained.ActiveLine()->Id == id &&
					retained.ActiveText() == "Charset retained edit Ω😀" && retained.IsModified() && retained.CanUndo(),
				"A strict wrong-charset conversion did not surface BadInput or changed the retained document");
		Pass("ModelCharsetAssSsaSrtExplicitDecodeConversionAndWrongEncodingPreserveContracts");
	}

	void ModelMicroDvdFpsChoicesCancellationAndSubDiscrimination() {
		WriteMicroDvdFixture("microdvd-header.sub");
		WriteMicroDvdFixture("microdvd-no-header.sub", false);
		auto choice = std::make_shared<ScriptedFpsChoice>();
		choice->selection = 0;
		MicroDVDSubtitleFormat reader;
		AssFile imported;
		auto const video_settings = CaptureMicroDVDImportSettings(agi::vfr::Framerate(20.));
		Require(reader.ReadFile(&imported, "microdvd-header.sub", "UTF-8", video_settings, choice), "Embedded MicroDVD FPS did not finish parsing");
		Require(choice->requests.empty(), "Embedded MicroDVD FPS unnecessarily requested a user/video choice");
		RequireMicroDvdRows(imported, {980, 1980, 2980}, {1980, 2980, 3980});
		auto const standard_settings = CaptureMicroDVDImportSettings();
		choice->selection = 3;
		Require(reader.ReadFile(&imported, "microdvd-no-header.sub", "UTF-8", standard_settings, choice), "Standard MicroDVD FPS selection was not accepted");
		Require(choice->requests.size() == 1, "Headerless MicroDVD did not request FPS exactly once");
		RequireFpsChoices(choice->requests.back());
		RequireMicroDvdRows(imported, {980, 1980, 2980}, {1980, 2980, 3980});
		choice->selection = 0;
		Require(reader.ReadFile(&imported, "microdvd-no-header.sub", "UTF-8", video_settings, choice), "Loaded CFR video FPS selection was not accepted");
		Require(choice->requests.size() == 2, "Loaded CFR MicroDVD import requested FPS more than once");
		RequireFpsChoices(choice->requests.back(), "From video (20)");
		RequireMicroDvdRows(imported, {1225, 2475, 3725}, {2475, 3725, 4975});
		Pass("ModelMicroDvdEmbeddedStandardAndVideoCfrFpsUseExactBoundaries");

		WriteFixture("microdvd-retained.ass");
		SubtitleDocument retained;
		retained.Load("microdvd-retained.ass");
		Require(retained.ApplyText("Retained MicroDVD owner Ω😀"), "MicroDVD cancellation fixture did not become dirty");
		auto const revision = retained.Revision();
		auto const source = ReadBytes("microdvd-no-header.sub");
		auto const original = retained.ActiveLine()->GetEntryData();
		auto const id = retained.ActiveLine()->Id;
		for (auto const selection : std::array<std::optional<int>, 3>{std::nullopt, -1, 11}) {
			choice->selection = selection;
			Require(!reader.ReadFile(&imported, "microdvd-no-header.sub", "UTF-8", standard_settings, choice),
					"Cancelled or invalid MicroDVD FPS selection was reported as successful parsing");
			RequireFailure([&] { retained.Load("microdvd-no-header.sub", "UTF-8", {}, {.microdvd = standard_settings}, choice); },
						   "Cancelled or invalid FPS choice adopted an empty MicroDVD document");
			Require(retained.Path() == "microdvd-retained.ass" && retained.Revision() == revision && retained.IsModified() && retained.CanUndo() &&
						retained.ActiveLine()->Id == id && retained.ActiveLine()->GetEntryData() == original && ReadBytes("microdvd-no-header.sub") == source,
					"Cancelled or invalid MicroDVD FPS changed the prior owner, history, identity or source bytes");
		}
		std::stop_source stopped;
		stopped.request_stop();
		RequireFailure([&] { reader.ReadFile(&imported, "microdvd-no-header.sub", "UTF-8", standard_settings, choice, stopped.get_token()); },
					   "A stopped MicroDVD read returned ordinary FPS cancellation instead of exposing cancellation");
		{
			std::ofstream out("non-microdvd.sub", std::ios::binary);
			out << "[INFORMATION]\n[TITLE]Other SUB format\n[SUBTITLE]\n00:00:01.00,00:00:02.00\nNot MicroDVD";
			Require(static_cast<bool>(out), "Could not create the non-MicroDVD SUB artifact");
		}
		auto const choices_before = choice->requests.size();
		Require(!reader.CanReadFile("non-microdvd.sub", "UTF-8"), "MicroDVD sniffing accepted an unrelated SUB dialect");
		RequireFailure([&] { retained.Load("non-microdvd.sub", "UTF-8", {}, {.microdvd = standard_settings}, choice); }, "Ordinary SUB intake accepted non-MicroDVD content");
		Require(retained.Path() == "microdvd-retained.ass" && retained.Revision() == revision && retained.ActiveLine()->Id == id &&
					retained.ActiveLine()->GetEntryData() == original && choice->requests.size() == choices_before,
				"Rejected SUB sniffing changed the old owner or unnecessarily requested FPS");
		Pass("ModelMicroDvdCancelledInvalidAndForeignSubNeverAdoptEmptyOwner");
	}

	void ModelMicroDvdSnapshotOwnsResolutionCatalogAndVideoVfr() {
		agi::Options options("microdvd-snapshot-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "microdvd-snapshot-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		AssStyleStorage catalog;
		catalog.LoadCatalog("MicroDvdSnapshot");
		catalog.clear();
		auto style = std::make_unique<AssStyle>();
		style->font = "MicroDVD Snapshot Sans";
		style->fontsize = 37;
		style->Margin = {13, 24, 35};
		style->UpdateData();
		catalog.push_back(std::move(style));
		catalog.Save();
		OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(false);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(901);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(507);
		OPT_SET("Subtitle Format/MicroDVD/Default Style Catalog")->SetString("MicroDvdSnapshot");
		auto video = MicroDvdVfrFixture();
		auto const snapshot = CaptureMicroDVDImportSettings(video);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(1600);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(900);
		OPT_SET("Subtitle Format/MicroDVD/Default Style Catalog")->SetString("");
		catalog[0]->font = "Changed Sans";
		catalog[0]->fontsize = 99;
		catalog[0]->UpdateData();
		catalog.Save();
		video = agi::vfr::Framerate(30.);
		WriteMicroDvdFixture("microdvd-vfr-snapshot.sub", false);
		auto const bytes = ReadBytes("microdvd-vfr-snapshot.sub");
		auto choice = std::make_shared<ScriptedFpsChoice>();
		choice->selection = 0;
		auto require_defaults = [&](AssFile const& file) {
			Require(file.GetScriptInfo("PlayResX") == "901" && file.GetScriptInfo("PlayResY") == "507" && file.Styles.size() == 1 &&
						file.Styles.front().font == "MicroDVD Snapshot Sans" && file.Styles.front().fontsize == 37 &&
						file.Styles.front().Margin == std::array<int, 3>{13, 24, 35},
					"MicroDVD import re-read mutable default resolution, catalog selection or stored styles after capture");
		};
		MicroDVDSubtitleFormat reader;
		AssFile imported;
		for (int reuse = 0; reuse < 2; ++reuse) {
			Require(reader.ReadFile(&imported, "microdvd-vfr-snapshot.sub", "UTF-8", snapshot, choice), "Owned MicroDVD VFR snapshot was not accepted");
			RequireFpsChoices(choice->requests.back(), "From video (VFR)");
			RequireMicroDvdRows(imported, {735, 1485, 2970}, {1485, 2970, 4470});
			require_defaults(imported);
			imported.Events.front().Text = "Stale imported event";
			imported.Styles.front().fontsize = 10;
		}
		SubtitleDocument first, replacement;
		first.Load("microdvd-vfr-snapshot.sub", "UTF-8", {}, {.microdvd = snapshot}, choice);
		Require(first.ApplyText("Independent MicroDVD owner edit"), "MicroDVD snapshot owner rejected a live edit");
		replacement.Load("microdvd-vfr-snapshot.sub", "UTF-8", {}, {.microdvd = snapshot}, choice);
		RequireMicroDvdRows(*replacement.ReadOnlyFile(), {735, 1485, 2970}, {1485, 2970, 4470});
		require_defaults(*replacement.ReadOnlyFile());
		Require(snapshot.initial_file.Events.empty() && snapshot.initial_file.Styles.front().fontsize == 37 && first.CanUndo() &&
					first.ActiveText() == "Independent MicroDVD owner edit" && !replacement.CanUndo() && !replacement.IsModified() &&
					ReadBytes("microdvd-vfr-snapshot.sub") == bytes && choice->requests.size() == 4,
				"MicroDVD snapshot reuse aliased document edits, retained stale events or changed its source bytes");
		Pass("ModelMicroDvdSnapshotOwnsResolutionCatalogAndVideoVfrAcrossReuse");
	}

	void Click(EditorAction action) {
		auto *button = editor->GetButton(action);
		Require(button->GetEnabled(), "The requested editor button was disabled");
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
	}

	void SetBody(std::string const& text) {
		auto *text_box = editor->GetTextEditor();
		Require(text_box->GetEnabled(), "The text editor was disabled before a draft edit");
		text_box->SelectAll();
		text_box->SetSelectionText(ToGac(text));
		Require(!editor->HasDraft() && ui_document.ActiveText() == text && FromGac(text_box->GetText()) == text, "The real text control did not publish its live body");
		Require(!text_box->CanUndo() && !text_box->CanRedo(), "The native text box retained a second undo authority");
	}

	void WaitForCompletionPost() {
		std::unique_lock lock(pending_mutex);
		Require(pending_cv.wait_for(lock, std::chrono::seconds(5), [&] { return !pending.empty(); }),
				"The real subtitle worker did not post completion before its deadline");
	}

	void PumpCompletion() {
		Require(std::this_thread::get_id() == gui_thread && loader.IsLoading(), "Editor completion requires its active loader on the GUI thread");
		auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (loader.IsLoading()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(pending_mutex);
				Require(pending_cv.wait_until(lock, deadline, [&] { return !pending.empty(); }),
						"The editor subtitle worker did not complete before its total deadline");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(std::chrono::steady_clock::now() <= deadline, "Editor completion callbacks exceeded their total deadline");
		}
		Require(!loader.IsLoading(), "The completed editor load did not become idle");
	}

	void Open(agi::fs::path const& path) {
		dialogs->open_path = path;
		Click(EditorAction::Open);
	}

	bool ClosingEvent() {
		GuiRequestEventArgs args(window->GetBoundsComposition());
		window->WindowClosing.Execute(args);
		return !args.cancel;
	}

	void PreviewKey(VKEY key) {
		auto *source = window->GetBoundsComposition();
		int propagated = 0;
		auto handler = source->GetEventReceiver()->keyDown.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& args) {if(args.code==key) ++propagated; });
		Require(window->GetGraphicsHost()->SetFocus(editor->GetTextEditor()->GetFocusableComposition()), "Cannot set the editor's framework focus");
		auto command = key == VKEY::KEY_RETURN ? L"!KeyPress:Ctrl+Enter" : key == VKEY::KEY_Z ? L"!KeyPress:Ctrl+Z"
																							  : L"!KeyPress:Ctrl+Y";
		try {
			aegisub::gacui::smoke::OwnedKeyIo(*window).Run(command);
		}
		catch (...) {
			source->GetEventReceiver()->keyDown.Detach(handler);
			throw;
		}
		source->GetEventReceiver()->keyDown.Detach(handler);
		Require(propagated == 0, "The editor did not intercept its Ctrl command");
	}
	bool HasRenderedLabel(GuiGraphicsComposition *composition, std::string const& text) const {
		if (auto *label = dynamic_cast<vl::presentation::elements::GuiSolidLabelElement *>(composition->GetOwnedElement().Obj())) {
			if (FromGac(label->GetText()) == text) {
				return true;
			}
		}
		for (auto *child : composition->Children()) {
			if (HasRenderedLabel(child, text)) {
				return true;
			}
		}
		return false;
	}

	void EditorRefreshesRealizedCells() {
		auto *grid = editor->GetGrid();
		grid->EnsureItemVisible(100);
		Require(grid->GetArranger()->GetVisibleStyle(100) != nullptr, "The middle document row was not actually realized");
		GuiItemMouseEventArgs click(grid->GetBoundsComposition());
		click.itemIndex = 100;
		click.left = true;
		grid->ItemLeftButtonDown.Execute(click);
		Require(ui_document.ActiveRow() == 100 && FromGac(editor->GetTextEditor()->GetText()) == "row-100",
				"Clicking the realized middle row did not update the current-text editor");
		auto viewport = grid->GetViewPosition();
		Require(viewport.y > 0, "The viewport preservation check did not start scrolled");
		SetBody("Updated visible row 😀");
		auto *row = grid->GetArranger()->GetVisibleStyle(100);
		Require(grid->GetViewPosition() == viewport && row != nullptr && HasRenderedLabel(row, "Updated visible row 😀") && ui_document.SelectedRows() == std::vector<int>{100},
				"Apply lost the scrolled viewport, selection, or actual native cell text");
		Click(EditorAction::Undo);
		row = grid->GetArranger()->GetVisibleStyle(100);
		Require(row != nullptr && HasRenderedLabel(row, "row-100"), "Undo did not refresh the realized native text cell");
		Click(EditorAction::Redo);
		row = grid->GetArranger()->GetVisibleStyle(100);
		Require(row != nullptr && HasRenderedLabel(row, "Updated visible row 😀"), "Redo did not refresh the realized native text cell");
		Click(EditorAction::Save);
		auto saved = ReadAssFileForCore("viewport.ass", "UTF-8");
		auto event = saved.Events.begin();
		std::advance(event, 100);
		Require(event->Text.get() == "Updated visible row 😀", "Saving the middle active line updated the wrong event");
		Open("ui.ass");
		PumpCompletion();
		Pass("EditorApplyRefreshesRealizedCellsWithoutJumpingViewport");
	}

	void EditorControlsRoundTrip() {
		auto *text_box = editor->GetTextEditor();
		auto original = LongText("Original");
		auto bytes = ReadBytes("ui.ass");
		Require(FromGac(text_box->GetText()) == original, "The editor loaded only the grid's truncated display text");
		auto wide_original = ToGac(original);
		auto globe = std::wstring(wide_original.Buffer(), static_cast<std::size_t>(wide_original.Length())).find(L"🌏");
		Require(globe != std::wstring::npos, "The non-BMP text fixture did not contain its sentinel");
		auto column = static_cast<int>(globe);
		text_box->SetCaret(TextPos(0, column), TextPos(0, column + 2));
		auto const actor = editor->GetActorEditor()->GetText();
		auto const end_time = editor->GetEndEditor()->GetText();
		editor->GetActorEditor()->SetText(L"uncommitted actor");
		editor->GetEndEditor()->SetText(L"invalid timing draft");
		int publications = 0;
		bool undo_ready_at_publication = false;
		{
			editor->SetCommandChangedCallback([&] {
				++publications;
				undo_ready_at_publication = editor->QueryCommand("edit/undo").enabled;
			});
			auto clear_callback = agi::make_scope_exit([&] { editor->SetCommandChangedCallback({}); });
			text_box->SetSelectionText(L"✨🌟");
		}
		Require(publications == 1 && undo_ready_at_publication, "The standalone body edit did not publish completed Undo eligibility exactly once");
		Require(editor->GetActorEditor()->GetText() == L"uncommitted actor" && editor->GetEndEditor()->GetText() == L"invalid timing draft",
				"A native body edit replaced a raw metadata or timing draft");
		editor->GetActorEditor()->SetText(actor);
		editor->GetEndEditor()->SetText(end_time);
		auto edited = original;
		edited.replace(edited.find("🌏"), std::string("🌏").size(), "✨🌟");
		Require(!editor->HasDraft() && FromGac(text_box->GetText()) == edited && ui_document.ActiveText() == edited && ui_document.CanUndo() && ui_document.IsModified(),
				"Typing failed to publish the complete non-BMP edit into shared history");
		Require(!text_box->CanUndo() && !text_box->CanRedo() && !text_box->Undo(),
				"Native undo remained independently available for an unapplied draft");
		Require(editor->GetGrid()->GetEnabled() && editor->GetButton(EditorAction::Undo)->GetEnabled() && !editor->GetButton(EditorAction::Apply)->GetVisible() && !editor->GetButton(EditorAction::Discard)->GetVisible(),
				"Live editing blocked row navigation/history or exposed generic Apply/Discard");
		Require(!editor->HasDraft() && ui_document.ActiveText() == edited && ui_document.IsModified(),
				"Apply did not commit the complete draft through shared history");
		RequireBookmark(ui_document, {.insertion_point = column + 3, .selection_start = column + 3, .selection_end = column + 3});
		Require(ReadBytes("ui.ass") == bytes, "Typing or Apply wrote the file without Save");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == original && FromGac(text_box->GetText()) == original && !ui_document.IsModified(),
				"The Undo button did not restore the complete original document and control text");
		Require(text_box->GetCaretBegin() == TextPos(0, column) && text_box->GetCaretEnd() == TextPos(0, column + 2),
				"Undo did not restore the UTF-16 selection around the original non-BMP character");
		Click(EditorAction::Redo);
		Require(ui_document.ActiveText() == edited && FromGac(text_box->GetText()) == edited && !text_box->CanUndo() && !text_box->CanRedo(),
				"Redo restored the wrong text or introduced native undo history");
		Require(text_box->GetCaretBegin() == TextPos(0, column + 3) && text_box->GetCaretEnd() == TextPos(0, column + 3),
				"Redo did not restore the post-edit UTF-16 caret");
		Click(EditorAction::Save);
		Require(!ui_document.IsModified() && ReadAssFileForCore("ui.ass", "UTF-8").Events.front().Text.get() == edited,
				"The Save button did not persist the Unicode edit");
		dialogs->save_path = "ui-saved.ass";
		Click(EditorAction::SaveAs);
		Require(ui_document.Path() == agi::fs::path("ui-saved.ass") && !ui_document.IsModified() && ReadAssFileForCore("ui-saved.ass", "UTF-8").Events.front().Text.get() == edited,
				"The SaveAs button did not publish the chosen ASS file");
		Require(dialogs->save_requests == 1 && errors.empty(), "The happy-path controls used an unexpected dialog or reported an error");
		Pass("EditorControlsApplyUndoRedoSaveFullUnicodeText");
	}

	void EditorMultilineReverseBookmark() {
		auto *text_box = editor->GetTextEditor();
		auto original = ui_document.ActiveText();
		auto original_length = static_cast<int>(text_box->GetText().Length());
		auto bytes = ReadBytes(ui_document.Path());
		text_box->SelectAll();
		auto const replacement_revision = ui_document.Revision();
		Require(editor->ReplaceBodySelection("A🙂\r\nB🌏\nC"), "The application-owned ASS multiline replacement was rejected");
		text_box->SetCaret(TextPos(0, 8), TextPos(0, 1));
		Require(FromGac(text_box->GetText()) == ui_document.ActiveText() && text_box->GetDocument()->paragraphs.Count() == 1,
				"Live ASS replacement did not keep one exact source paragraph in the viewer");
		Require(ui_document.ActiveText() == R"(A🙂\NB🌏\NC)" && ui_document.Revision() == replacement_revision + 1 && !editor->HasDraft(),
				"Live editing did not normalize the complete multiline input in exactly one global transaction");
		RequireBookmark(ui_document, {.insertion_point = 1, .selection_start = 1, .selection_end = 8});
		Require(text_box->GetCaretBegin() == TextPos(0, 8) && text_box->GetCaretEnd() == TextPos(0, 1),
				"Live editing lost the direction or UTF-16 source offsets of the reverse ASS selection");
		PreviewKey(VKEY::KEY_Z);
		Require(ui_document.ActiveText() == original && !ui_document.IsModified() && text_box->GetCaretBegin() == TextPos(0, 0) && text_box->GetCaretEnd() == TextPos(0, original_length),
				"Ctrl+Z did not restore the clean pre-draft text and bookmark");
		PreviewKey(VKEY::KEY_Y);
		Require(ui_document.ActiveText() == R"(A🙂\NB🌏\NC)" && text_box->GetCaretBegin() == TextPos(0, 8) && text_box->GetCaretEnd() == TextPos(0, 1) && !text_box->CanUndo() && !text_box->CanRedo(),
				"Ctrl+Y did not restore the normalized reverse bookmark exclusively through shared history");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == original && !ui_document.IsModified() && ReadBytes(ui_document.Path()) == bytes,
				"Multiline history or shortcuts wrote to disk without Save");
		text_box->SetCaret(TextPos(0, original_length), TextPos(0, original_length));
		text_box->SetSelectionText(L"a");
		text_box->SetSelectionText(L"b");
		text_box->SetSelectionText(L"中");
		Require(ui_document.ActiveText() == original + "ab中" && !editor->HasDraft(), "Consecutive committed text events were not live");
		PreviewKey(VKEY::KEY_Z);
		Require(ui_document.ActiveText() == original && !ui_document.IsModified(), "A typing run required per-character Undo");
		PreviewKey(VKEY::KEY_Y);
		Require(ui_document.ActiveText() == original + "ab中", "Redo did not restore the complete typing run");
		Click(EditorAction::Save);
		text_box->SetSelectionText(L"d");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == original + "ab中" && !ui_document.IsModified(), "Typing amended through the saved history boundary");
		// Return to a clean persisted baseline for the failure/close cases.
		Click(EditorAction::Undo);
		Click(EditorAction::Save);
		Require(editor->SetTimingDraft(1700, 2200), "Could not stage independent audio timing");
		auto const saved_body = ui_document.ActiveText();
		auto const start = ui_document.ActiveLine()->Start.GetMillisecond();
		auto const end = ui_document.ActiveLine()->End.GetMillisecond();
		Require(window->GetGraphicsHost()->SetFocus(editor->GetStartEditor()->GetFocusableComposition()), "Cannot focus timing input for native Enter");
		aegisub::gacui::smoke::OwnedKeyIo(*window).Run(L"!KeyPress:Enter");
		Require(!editor->HasDraft() && ui_document.ActiveText() == saved_body && ui_document.ActiveLine()->Start.GetMillisecond() == 1700 && ui_document.ActiveLine()->End.GetMillisecond() == 2200, "Enter in the time field did not commit only the staged timing");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == saved_body && ui_document.ActiveLine()->Start.GetMillisecond() == start && ui_document.ActiveLine()->End.GetMillisecond() == end && !ui_document.IsModified(), "Independent timing Undo lost the body or saved boundary");
		Require(window->GetGraphicsHost()->SetFocus(text_box->GetFocusableComposition()), "Cannot focus the editor for native Unicode input");
		text_box->SetCaret(TextPos(0, 1), TextPos(0, 4));
		auto const before_pair = ui_document.TextSelection();
		auto const before_revision = ui_document.Revision();
		aegisub::gacui::smoke::OwnedKeyIo io(*window);
		io.Run(vl::WString(L"!Type:") + vl::WString::FromChar(static_cast<wchar_t>(0xD83D)));
		Require(ui_document.ActiveText() == saved_body && ui_document.Revision() == before_revision && !ui_document.IsModified() && errors.empty(), "A high-surrogate event truncated or committed the body before the low surrogate");
		RequireBookmark(ui_document, before_pair);
		auto const before_invalid_save = ReadBytes(ui_document.Path());
		RequireFailure([&] { editor->Save(); }, "Saving an incomplete native surrogate silently persisted the old model");
		Require(ReadBytes(ui_document.Path()) == before_invalid_save && !editor->InsertLine(false) && !editor->GetGrid()->GetEnabled(), "Incomplete Unicode input allowed destructive navigation or changed the saved file");
		io.Run(vl::WString(L"!Type:") + vl::WString::FromChar(static_cast<wchar_t>(0xDE00)));
		auto pair_body = saved_body;
		pair_body.replace(1, 3, "😀");
		Require(ui_document.ActiveText() == pair_body && ui_document.Revision() == before_revision + 1 && FromGac(text_box->GetText()) == pair_body && !editor->HasDraft() && errors.empty(), "Native surrogate-pair input did not commit the full Unicode body exactly once");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == saved_body && !ui_document.IsModified() && text_box->GetCaretBegin() == TextPos(0, 1) && text_box->GetCaretEnd() == TextPos(0, 4), "Unicode input Undo lost the pre-pair replacement selection");
		Click(EditorAction::Redo);
		Require(ui_document.ActiveText() == pair_body && text_box->GetCaretBegin() == TextPos(0, 3) && text_box->GetCaretEnd() == TextPos(0, 3), "Unicode input Redo lost the complete surrogate-pair caret");
		Click(EditorAction::Undo);
		Require(window->GetGraphicsHost()->SetFocus(text_box->GetFocusableComposition()), "Cannot focus the body for pending-input cancellation");
		auto const cancel_revision = ui_document.Revision();
		auto const cancel_bytes = ReadBytes(ui_document.Path());
		io.Run(vl::WString(L"!Type:") + vl::WString::FromChar(static_cast<wchar_t>(0xD83D)));
		Require(!editor->GetGrid()->GetEnabled() && ui_document.ActiveText() == saved_body && ui_document.Revision() == cancel_revision, "Buffered high-surrogate input did not close the navigation gate");
		Require(window->GetGraphicsHost()->SetFocus(editor->GetStartEditor()->GetFocusableComposition()), "Cannot leave the body to cancel pending native input");
		std::ofstream("editor-pending-focus.tsv") << "grid-enabled\t" << editor->GetGrid()->GetEnabled() << "\nrevision\t" << ui_document.Revision() << "\nexpected-revision\t" << cancel_revision << "\nbody-unchanged\t" << (ui_document.ActiveText() == saved_body) << '\n';
		Require(editor->GetGrid()->GetEnabled(), "Focus loss left the body navigation gate closed");
		Require(editor->Save(), "Saving after native focus-loss cancellation was rejected");
		Require(ui_document.ActiveText() == saved_body && ui_document.Revision() == cancel_revision + 1, "Focus-loss cancellation changed the body or ordinary save publication");
		Require(ReadBytes(ui_document.Path()) == cancel_bytes, "Saving after focus-loss cancellation changed persisted bytes");
		Require(window->GetGraphicsHost()->SetFocus(text_box->GetFocusableComposition()), "Cannot refocus the body after pending-input cancellation");
		io.Run(vl::WString(L"!Type:") + vl::WString::FromChar(static_cast<wchar_t>(0xDE00)));
		Require(ui_document.ActiveText() == saved_body && ui_document.Revision() == cancel_revision + 1 && !ui_document.IsModified(), "An orphan low surrogate committed after focus-loss cancellation");
		Pass("EditorMultilineShortcutsRestoreReverseUtf16Bookmark");
	}

	void EditorAudioTimingGestures() {
		using aegisub::gacui::AudioTimingEdit;
		using aegisub::gacui::AudioTimingEditKind;
		auto select = [&](int row, bool ctrl = false) {
			auto *grid = editor->GetGrid();
			GuiItemMouseEventArgs args(grid->GetBoundsComposition());
			args.itemIndex = row;
			args.left = true;
			args.ctrl = ctrl;
			grid->ItemLeftButtonDown.Execute(args);
		};
		select(1);
		select(0, true);
		auto const first = *ui_document.TimingRange(0);
		auto const second = *ui_document.TimingRange(1);
		auto const body = ui_document.ActiveText();
		auto require_range = [&](int row, std::int64_t start, std::int64_t end) {
			Require(editor->GetTimingRange(row) == std::pair{start, end}, "Audio gesture changed the wrong row or opposite boundary");
		};
		Require(editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::Start, .original_start = first.first, .original_end = first.second, .target_ms = 1500, .begin = true}), "Active start gesture was rejected");
		require_range(0, 1500, first.second);
		require_range(1, second.first, second.second);
		Require(ui_document.TimingRange(0) == first && !ui_document.IsModified() && editor->HasDraft(), "Audio gesture committed before the timing command");
		Require(editor->CommitTiming() && ui_document.TimingRange(1) == second, "Active marker commit modified an unrelated selected row");
		Click(EditorAction::Undo);
		Require(editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::End, .original_start = first.first, .original_end = first.second, .target_ms = 7000, .selected = true, .begin = true}), "Selected end gesture was rejected");
		require_range(0, first.first, 7000);
		require_range(1, second.first, 7000);
		Require(editor->CommitTiming(), "Selected endpoints were not committed atomically");
		Click(EditorAction::Undo);
		Require(ui_document.TimingRange(0) == first && ui_document.TimingRange(1) == second && !ui_document.IsModified(), "One Undo did not restore all selected endpoints");
		Require(editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::Translate, .original_start = first.first, .original_end = first.second, .start = first.first + 500, .end = first.second + 500, .selected = true, .begin = true}), "Selected translation was rejected");
		require_range(0, first.first + 500, first.second + 500);
		require_range(1, second.first + 500, second.second + 500);
		editor->DiscardTiming();
		Require(ui_document.ActiveText() == body && !ui_document.IsModified() && !editor->HasDraft(), "Cancelling audio timing changed live text or history");
		// Give the inactive line a start coincident with the active end. Ctrl
		// must move that physical marker, not the inactive line's other edge.
		ui_document.ApplyTiming(std::vector<aegisub::gacui::SubtitleTimingEdit>{{.row = 1, .start_ms = first.second, .end_ms = second.second}});
		editor->GetGrid()->RefreshRows(false);
		select(0);
		Require(editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::End, .original_start = first.first, .original_end = first.second, .target_ms = 4800, .coincident = true, .begin = true}, {1}), "Coincident endpoint gesture was rejected");
		require_range(0, first.first, 4800);
		require_range(1, 4800, second.second);
		Require(editor->CommitTiming(), "Coincident active/inactive endpoints were not committed");
		Click(EditorAction::Undo);
		Require(ui_document.TimingRange(0) == first && ui_document.TimingRange(1) == std::pair{first.second, second.second}, "Coincident endpoint Undo was not one transaction");
		Click(EditorAction::Undo);
		Require(ui_document.TimingRange(1) == second && !ui_document.IsModified() && ui_document.ActiveText() == body, "Timing gesture checks did not restore the clean body baseline");
		select(0);
		Require(editor->CommitTiming(true) && ui_document.ActiveRow() == 1 && editor->GetTimingRange() == second && !editor->HasDraft(), "Commit-next reset an already timed next line");
		Require(!editor->NavigateTiming(1) && ui_document.RowCount() == 2, "Plain next created a line at EOF");
		Require(editor->NavigateTiming(-1) && editor->NavigateTiming(1, true) && editor->GetTimingRange() == std::pair{first.second, first.second + 3000} && editor->HasDraft() && ui_document.TimingRange(1) == second, "Default-next did not stage its distinct reset range");
		editor->DiscardTiming();
		Require(editor->CommitTiming(true) && ui_document.RowCount() == 3 && ui_document.ActiveRow() == 2 && ui_document.ActiveText().empty() && editor->GetTimingRange() == std::pair{second.second, second.second + 3000}, "Commit-next did not create a default line at EOF");
		Click(EditorAction::Undo);
		Require(ui_document.RowCount() == 2 && !ui_document.IsModified(), "Undo did not remove exactly the EOF-created line");
		select(1);
		Require(editor->NavigateTiming(1, true) && ui_document.RowCount() == 3 && editor->GetTimingRange() == std::pair{second.second, second.second + 3000}, "Default-next did not create a line at EOF");
		Click(EditorAction::Undo);
		ui_document.ApplyTiming(std::vector<aegisub::gacui::SubtitleTimingEdit>{{.row = 1, .start_ms = 0, .end_ms = 0}});
		editor->GetGrid()->RefreshRows(false);
		select(0);
		Require(editor->NavigateTiming(1) && editor->GetTimingRange() == std::pair<std::int64_t, std::int64_t>{0, 0} && !editor->HasDraft(), "Plain next reset an untimed line");
		Require(editor->NavigateTiming(-1), "Plain previous did not return to the active baseline");
		Require(editor->CommitTiming(true) && ui_document.ActiveRow() == 1 && editor->GetTimingRange() == std::pair{first.second, first.second + 3000} && editor->HasDraft() && ui_document.TimingRange(1) == std::pair<std::int64_t, std::int64_t>{0, 0}, "Commit-next did not stage default timing for an untimed next line");
		editor->DiscardTiming();
		Click(EditorAction::Undo);
		Require(ui_document.TimingRange(1) == second && !ui_document.IsModified(), "Next-mode tests did not restore the saved timing baseline");
		select(0);
		select(1);
		select(0, true);
		Require(editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::Translate, .original_start = first.first, .original_end = first.second, .start = first.first + 100, .end = first.second + 100, .selected = true, .begin = true}) && editor->CommitTiming(false, true), "First automatic drag update did not commit");
		Require(editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::Translate, .original_start = first.first, .original_end = first.second, .start = first.first + 200, .end = first.second + 200, .selected = true}) && editor->CommitTiming(false, true), "Second automatic drag update did not commit");
		Require(ui_document.TimingRange(0) == std::pair{first.first + 200, first.second + 200} && ui_document.TimingRange(1) == std::pair{second.first + 200, second.second + 200}, "Automatic translation compounded absolute deltas or lost selected offsets");
		Require(editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::Translate, .original_start = first.first, .original_end = first.second, .start = first.first + 200, .end = first.second + 200, .selected = true, .finish = true}), "Automatic gesture finish was rejected");
		Click(EditorAction::Undo);
		Require(ui_document.TimingRange(0) == first && ui_document.TimingRange(1) == second && !ui_document.IsModified(), "One Undo did not restore every update of the automatic gesture");
		Click(EditorAction::Redo);
		Require(ui_document.TimingRange(1) == std::pair{second.first + 200, second.second + 200}, "Automatic gesture Redo lost its final per-row endpoints");
		Click(EditorAction::Undo);
		select(0);
		Require(editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::Start, .original_start = first.first, .original_end = first.second, .target_ms = 1600, .begin = true}), "Could not begin the stale-capture timing check");
		select(1);
		auto const after_navigation = ui_document.Revision();
		Require(!editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::Start, .original_start = first.first, .original_end = first.second, .target_ms = 1800}) && !editor->SetAudioTimingDraft({.kind = AudioTimingEditKind::Start, .original_start = first.first, .original_end = first.second, .target_ms = 1800, .finish = true}) && ui_document.TimingRange(1) == second && ui_document.Revision() == after_navigation && !editor->HasDraft(), "Late native drag callbacks retimed a replacement active row");
		select(0);
		Pass("EditorAudioTimingGesturesPreserveSelectedAndCoincidentBoundaries");
	}

	void EditorDraftAndLoadGuards() {
		SetBody(LongText("Live unsaved"));
		editor->GetStartEditor()->SetText(L"invalid pending timing");
		auto draft_text = FromGac(editor->GetTextEditor()->GetText());
		auto committed_text = ui_document.ActiveText();
		auto path = ui_document.Path();
		auto revision = ui_document.Revision();
		auto can_redo = ui_document.CanRedo();
		auto bytes = ReadBytes(path);
		auto assert_preserved = [&] {
			Require(ui_document.Path() == path && ui_document.Revision() == revision && ui_document.ActiveText() == committed_text && ui_document.IsModified() && ui_document.CanUndo() && ui_document.CanRedo() == can_redo && editor->HasDraft() && FromGac(editor->GetTextEditor()->GetText()) == draft_text && ReadBytes(path) == bytes,
					"An aborted open lost committed state, draft, history, path, or source bytes");
		};

		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Open("unicode.ass");
		Require(!loader.IsLoading(), "Cancel in the dirty-document guard still started loading");
		assert_preserved();
		Pass("EditorOpenCancelPreservesUnappliedDraftAndHistory");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("missing.ass");
		Require(loader.IsLoading(), "Discard then Open did not start the real reader");
		PumpCompletion();
		assert_preserved();
		Require(errors.size() == 1, "Failed Open did not report exactly one load error");
		Pass("EditorFailedOpenRetainsDraftUntilSuccessfulPublication");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("unicode.ass");
		WaitForCompletionPost();
		Require(!editor->GetTextEditor()->GetEnabled() && !editor->GetButton(EditorAction::Apply)->GetEnabled() && !editor->GetButton(EditorAction::Save)->GetEnabled() && !editor->GetGrid()->GetEnabled(),
				"Loading left editing or saving enabled");
		Require(!editor->ApplyText() && !editor->Save(), "Loading accepted an edit or Save command");
		Click(EditorAction::CancelLoad);
		PumpCompletion();
		assert_preserved();
		Require(errors.size() == 1 && editor->GetTextEditor()->GetEnabled(), "Cancelled Open reported an error or left editing disabled");
		Pass("EditorLoadingDisablesEditsAndCancellationPreservesDraft");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("unicode.ass");
		WaitForCompletionPost();
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Require(!ClosingEvent(), "Close Cancel during loading was accepted");
		PumpCompletion();
		assert_preserved();
		Pass("EditorCloseDuringLoadCancelsWorkerBeforeDirtyPrompt");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("unicode.ass");
		PumpCompletion();
		Require(ui_document.Path() == agi::fs::path("unicode.ass") && ui_document.RowCount() == 6 && !ui_document.IsModified() && !ui_document.CanUndo() && !editor->HasDraft() && FromGac(editor->GetTextEditor()->GetText()) == R"({\u1}你好 🌏\N日本語, café)",
				"Successful Open failed to replace the old document and draft together");
		Require(ReadBytes(path) == bytes, "Discard then Open saved the abandoned draft");
		Pass("EditorOpenDiscardPublishesDocumentAndClearsHistoryAtomically");
	}

	void EditorSaveAndCloseGuards() {
		SetBody("Saved before opening 🌏");
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		Open("empty.ass");
		Require(loader.IsLoading() && !ui_document.IsModified() && !editor->HasDraft() && ReadAssFileForCore("unicode.ass", "UTF-8").Events.front().Text.get() == "Saved before opening 🌏",
				"Save then Open did not persist the draft before replacement");
		PumpCompletion();
		Require(ui_document.RowCount() == 0 && !editor->GetTextEditor()->GetEnabled() && !editor->GetButton(EditorAction::Apply)->GetEnabled(),
				"Opening an empty document enabled editing a nonexistent line");
		Pass("EditorOpenSavePersistsDraftBeforeReplacement");

		Open("ui-saved.ass");
		PumpCompletion();
		SetBody("Close guard draft");
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Require(!ClosingEvent() && !editor->HasDraft() && ui_document.IsModified() && ui_document.ActiveText() == "Close guard draft" && FromGac(editor->GetTextEditor()->GetText()) == "Close guard draft",
				"Close Cancel dropped the live unsaved body");
		auto bytes = ReadBytes("ui-saved.ass");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Require(ClosingEvent() && ReadBytes("ui-saved.ass") == bytes, "Close Discard wrote the draft or blocked closing");
		SetBody("Close saved 😀");
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		Require(ClosingEvent() && !editor->HasDraft() && !ui_document.IsModified() && ReadAssFileForCore("ui-saved.ass", "UTF-8").Events.front().Text.get() == "Close saved 😀",
				"Close Save did not persist the draft before allowing close");
		Pass("EditorCloseSaveDiscardCancelUsesDirtyGuard");

		SetBody("Keep after failed close");
		std::ofstream("ui-saved.ass", std::ios::binary) << "External bytes must survive\n";
		auto path = ui_document.Path();
		auto revision = ui_document.Revision();
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		Require(!ClosingEvent() && ui_document.Path() == path && ui_document.Revision() == revision && ui_document.IsModified() && ui_document.ActiveText() == "Keep after failed close" && ReadBytes(path) == "External bytes must survive\n",
				"A failed Save allowed closing or lost unsaved/external data");
		Require(errors.size() == 2, "Failed close Save did not report exactly one additional error");
		Pass("EditorFailedCloseSavePreservesUnsavedAndExternalData");

		dialogs->save_path.clear();
		Click(EditorAction::SaveAs);
		Require(ui_document.Path() == path && ui_document.IsModified() && ui_document.ActiveText() == "Keep after failed close",
				"Cancelling SaveAs changed the current document");
		dialogs->save_path = "ui-final.ass";
		Click(EditorAction::SaveAs);
		Require(ui_document.Path() == agi::fs::path("ui-final.ass") && !ui_document.IsModified() && ReadAssFileForCore("ui-final.ass", "UTF-8").Events.front().Text.get() == "Keep after failed close",
				"SaveAs could not recover the unsaved document after an external-file conflict");
		Require(dialogs->decisions.empty(), "A dirty-state prompt was skipped");
		Pass("EditorSaveAsCancelAndRecoveryPreserveCurrentDocument");
	}

	void EditorRecentOpenPathUsesGuardedAdoptionAndAcceptedMru() {
		auto const original_path = ui_document.Path();
		agi::MRUManager recent("file05-mru.json", "{}");
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore_mru = agi::make_scope_exit([&] { config::mru = previous_mru; });
		auto expect_recent = [&](std::initializer_list<agi::fs::path> expected) {
			Require(*recent.Get("Subtitle") == std::vector<agi::fs::path>(expected), "Subtitle MRU order differs from the accepted input/save sequence");
		};
		WriteFixture("file05-first.ass");
		WriteFixture("file05-second.ass");
		Open("file05-first.ass");
		PumpCompletion();
		expect_recent({"file05-first.ass"});
		auto const picker_requests = dialogs->open_requests;
		editor->OpenPath("file05-second.ass");
		Require(loader.IsLoading(), "Path intake did not use the owned asynchronous reader");
		editor->OpenPath("file05-first.ass");
		PumpCompletion();
		Require(ui_document.Path() == "file05-second.ass" && dialogs->open_requests == picker_requests,
				"Path intake reopened the picker or a busy replacement displaced the accepted request");
		expect_recent({"file05-second.ass", "file05-first.ass"});
		GuiItemMouseEventArgs selection(editor->GetGrid()->GetBoundsComposition());
		selection.left = true;
		selection.itemIndex = 1;
		selection.ctrl = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(selection);
		Require(ui_document.ActiveRow() == 1 && ui_document.SelectedRows() == std::vector<int>({0, 1}) && ui_document.CanNavigateSelectionBack(),
				"Recent input preservation did not begin with nonfirst multiple selection and independent history");
		ui_document.ToggleSelectionAnchor();
		SetBody("Recent Ω😀 unsaved body");
		editor->GetTextEditor()->SetCaret(TextPos(0, 10), TextPos(0, 7));
		editor->GetStartEditor()->SetText(L"invalid recent timing");
		auto const revision = ui_document.Revision();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		auto const bookmark = ui_document.TextSelection();
		auto const anchor = ui_document.GetSelectionAnchor();
		auto const undo = ui_document.CanUndo(), redo = ui_document.CanRedo();
		auto const source_bytes = ReadBytes("file05-second.ass");
		auto assert_retained = [&] {
			auto const current_anchor = ui_document.GetSelectionAnchor();
			Require(ui_document.Path() == "file05-second.ass" && ui_document.Revision() == revision && ui_document.ActiveText() == "Recent Ω😀 unsaved body" &&
						ui_document.SelectedRows() == selected && ui_document.ActiveRow() == active && ui_document.IsModified() && ui_document.CanUndo() == undo &&
						ui_document.CanRedo() == redo && ui_document.CanNavigateSelectionBack() && anchor && current_anchor && current_anchor->line_id == anchor->line_id &&
						current_anchor->row == anchor->row && current_anchor->available == anchor->available && editor->HasDraft() &&
						editor->GetStartEditor()->GetText() == L"invalid recent timing" && editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 10) &&
						editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 7) && ReadBytes("file05-second.ass") == source_bytes,
					"Rejected recent intake changed live content, exact draft/caret, selection, pin/history or source bytes");
			RequireBookmark(ui_document, bookmark);
		};
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		editor->OpenPath("file05-first.ass");
		Require(!loader.IsLoading(), "Dirty Cancel started a recent reader");
		assert_retained();
		expect_recent({"file05-second.ass", "file05-first.ass"});
		recent.Add("Subtitle", "file05-missing.ass");
		auto const errors_before = errors.size();
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("file05-missing.ass");
		PumpCompletion();
		assert_retained();
		Require(errors.size() == errors_before + 1, "Missing recent input did not report exactly one error");
		expect_recent({"file05-second.ass", "file05-first.ass"});
		{
			std::ofstream malformed("file05-malformed.ass", std::ios::binary);
			malformed << "[Script Info]\nScriptType: v4.00+\n[Events]\nDialogue: malformed\n";
			Require(static_cast<bool>(malformed), "Could not create the malformed recent subtitle artifact");
		}
		recent.Add("Subtitle", "file05-malformed.ass");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("file05-malformed.ass");
		PumpCompletion();
		assert_retained();
		Require(errors.size() == errors_before + 2, "Malformed recent input did not report exactly one additional error");
		expect_recent({"file05-malformed.ass", "file05-second.ass", "file05-first.ass"});
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("file05-first.ass");
		WaitForCompletionPost();
		editor->CancelLoad();
		PumpCompletion();
		assert_retained();
		Require(errors.size() == errors_before + 2, "Cancelled recent input reported an error");
		expect_recent({"file05-malformed.ass", "file05-second.ass", "file05-first.ass"});
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("file05-first.ass");
		PumpCompletion();
		Require(ui_document.Path() == "file05-first.ass" && !editor->HasDraft() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() &&
					!ui_document.CanNavigateSelectionBack() && !ui_document.CanNavigateSelectionForward() && !ui_document.GetSelectionAnchor() &&
					ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>({0}),
				"Accepted recent input did not reset document-scoped history, draft, selection and pin at adoption");
		expect_recent({"file05-first.ass", "file05-malformed.ass", "file05-second.ass"});
		SetBody("Recent SaveAs Ω😀");
		dialogs->save_path = "file05-saved.ass";
		Click(EditorAction::SaveAs);
		expect_recent({"file05-saved.ass", "file05-first.ass", "file05-malformed.ass", "file05-second.ass"});
		recent.Add("Subtitle", "file05-second.ass");
		Require(editor->Save(), "Normal Save failed during recent promotion");
		expect_recent({"file05-saved.ass", "file05-second.ass", "file05-first.ass", "file05-malformed.ass"});
		editor->OpenPath("legacy.ssa");
		PumpCompletion();
		expect_recent({"legacy.ssa", "file05-saved.ass", "file05-second.ass", "file05-first.ass", "file05-malformed.ass"});
		SetBody("SaveAs must not retarget the requested recent path Ω😀");
		auto const legacy_revision = ui_document.Revision();
		dialogs->save_path.clear();
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		editor->OpenPath("file05-first.ass");
		Require(!loader.IsLoading() && ui_document.Path() == "legacy.ssa" && ui_document.Revision() == legacy_revision && ui_document.IsModified(),
				"Cancelled SaveAs during replacement started a reader or lost the previous unsaved document");
		expect_recent({"legacy.ssa", "file05-saved.ass", "file05-second.ass", "file05-first.ass", "file05-malformed.ass"});
		dialogs->save_path = "file05-save-before-open.ass";
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		editor->OpenPath(recent.GetEntry("Subtitle", 3));
		Require(loader.IsLoading() && ui_document.Path() == "file05-save-before-open.ass" && !ui_document.IsModified() &&
					ReadAssFileForCore("file05-save-before-open.ass", "UTF-8").Events.front().Text.get() == "SaveAs must not retarget the requested recent path Ω😀",
				"Save-before-replacement did not finish its distinct SaveAs transaction");
		expect_recent({"file05-save-before-open.ass", "legacy.ssa", "file05-saved.ass", "file05-second.ass", "file05-first.ass", "file05-malformed.ass"});
		PumpCompletion();
		Require(ui_document.Path() == "file05-first.ass" && dialogs->open_requests == picker_requests && dialogs->decisions.empty(),
				"SaveAs promotion retargeted the borrowed recent path or path intake unexpectedly reopened the picker");
		expect_recent({"file05-first.ass", "file05-save-before-open.ass", "legacy.ssa", "file05-saved.ass", "file05-second.ass", "file05-malformed.ass"});
		editor->OpenPath(original_path);
		PumpCompletion();
		Pass("EditorRecentOpenPathUsesGuardedAdoptionAndAcceptedMru");
	}

	void EditorTtxtIntakePreservesGuardedOwnerUntilAdoption() {
		auto const original_path = ui_document.Path();
		agi::MRUManager recent("ttxt-ui-mru.json", "{}");
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore_mru = agi::make_scope_exit([&] { config::mru = previous_mru; });
		WriteTtxtFixture("ttxt-ui-v10.ttxt", false);
		WriteTtxtFixture("ttxt-ui-v11.ttxt", true);
		auto const source10 = ReadBytes("ttxt-ui-v10.ttxt"), source11 = ReadBytes("ttxt-ui-v11.ttxt");
		auto const picker_requests = dialogs->open_requests;
		Open("ttxt-ui-v10.ttxt");
		PumpCompletion();
		RequireTtxtRows(*ui_document.ReadOnlyFile());
		auto const separator = dialogs->last_open_wildcard.find('|');
		Require(dialogs->open_requests == picker_requests + 1 && separator != std::string::npos &&
					dialogs->last_open_wildcard.substr(separator + 1) == "*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.mkv;*.mka;*.mks" &&
					ui_document.Path() == "ttxt-ui-v10.ttxt" && !ui_document.CanSave(),
				"Ordinary Open did not advertise and adopt TTXT through the shared conversion-only owner");
		GuiItemMouseEventArgs selection(editor->GetGrid()->GetBoundsComposition());
		selection.left = true;
		selection.itemIndex = 1;
		selection.ctrl = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(selection);
		ui_document.ToggleSelectionAnchor();
		SetBody("TTXT owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 5), TextPos(0, 1));
		editor->GetStartEditor()->SetText(L"invalid TTXT timing");
		auto const revision = ui_document.Revision();
		auto const bookmark = ui_document.TextSelection();
		auto const anchor = ui_document.GetSelectionAnchor();
		std::vector<std::pair<int, std::string>> owned_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			owned_rows.emplace_back(line.Id, line.GetEntryData());
		auto retained = [&] {
			auto const current_anchor = ui_document.GetSelectionAnchor();
			Require(ui_document.Path() == "ttxt-ui-v10.ttxt" && ui_document.Revision() == revision && ui_document.IsModified() && ui_document.CanUndo() &&
						!ui_document.CanRedo() && ui_document.SelectedRows() == std::vector<int>({0, 1}) && ui_document.ActiveRow() == 1 &&
						ui_document.CanNavigateSelectionBack() && anchor && current_anchor && current_anchor->line_id == anchor->line_id &&
						current_anchor->row == anchor->row && current_anchor->available == anchor->available && editor->HasDraft() &&
						editor->GetStartEditor()->GetText() == L"invalid TTXT timing" && editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 5) &&
						editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 1),
					"Rejected TTXT intake changed dirty document, draft, caret, selection or navigation owner");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> actual;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				actual.emplace_back(line.Id, line.GetEntryData());
			Require(actual == owned_rows && ReadBytes("ttxt-ui-v10.ttxt") == source10 && ReadBytes("ttxt-ui-v11.ttxt") == source11,
					"Rejected TTXT intake changed event identities, fields or input bytes");
		};
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Open("ttxt-ui-v11.ttxt");
		Require(!loader.IsLoading(), "Dirty TTXT Cancel started a reader");
		retained();
		dialogs->save_path.clear();
		auto const save_requests = dialogs->save_requests;
		Require(!editor->Save() && dialogs->save_requests == save_requests + 1 && dialogs->last_save_default_filename == "ttxt-ui-v10.ass",
				"TTXT Save did not request explicit ASS conversion or ignored chooser cancellation");
		retained();
		recent.Add("Subtitle", "ttxt-invalid-1.ttxt");
		auto const failed_order = *recent.Get("Subtitle");
		auto const errors_before = errors.size();
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("ttxt-invalid-1.ttxt");
		PumpCompletion();
		retained();
		Require(errors.size() == errors_before + 1 && *recent.Get("Subtitle") == failed_order,
				"TTXT parser failure did not report once and keep its MRU entry");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("ttxt-ui-v11.ttxt");
		WaitForCompletionPost();
		editor->CancelLoad();
		PumpCompletion();
		retained();
		Require(errors.size() == errors_before + 1 && *recent.Get("Subtitle") == failed_order,
				"Cancelled TTXT publication reported an error or added MRU");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("ttxt-ui-v11.ttxt");
		PumpCompletion();
		RequireTtxtRows(*ui_document.ReadOnlyFile());
		Require(ui_document.Path() == "ttxt-ui-v11.ttxt" && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() &&
					!editor->HasDraft() && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{0} &&
					editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Exact &&
					editor->GetStartEditor()->GetText() == L"0:00:01.250" && editor->GetEndEditor()->GetText() == L"0:00:03.500" &&
					!ui_document.CanNavigateSelectionBack() && !ui_document.CanNavigateSelectionForward() && !ui_document.GetSelectionAnchor() &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>({"ttxt-ui-v11.ttxt", "ttxt-invalid-1.ttxt", "ttxt-ui-v10.ttxt"}),
				"Accepted TTXT did not reset the previous owner and promote the exact source");
		std::vector<AssDialogue> expected_saved(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		expected_saved.front().Text = "Converted TTXT pending Ω😀";
		expected_saved.front().End = 4750;
		SetBody("Converted TTXT pending Ω😀");
		editor->GetEndEditor()->SetText(L"0:00:04.750");
		dialogs->save_path = "ttxt-ui-converted.ass";
		Require(editor->Save() && ui_document.Path() == "ttxt-ui-converted.ass" && ui_document.CanSave() && !ui_document.IsModified() && !editor->HasDraft() &&
					editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Ass &&
					editor->GetStartEditor()->GetText() == L"0:00:01.25" && editor->GetEndEditor()->GetText() == L"0:00:04.75",
				"TTXT Save did not finish its explicit ASS conversion and pending timing transaction");
		auto saved = ReadAssFileForCore("ttxt-ui-converted.ass", "UTF-8");
		Require(saved.Events.size() == 3 && saved.Events.front().Text.get() == "Converted TTXT pending Ω😀" && saved.Events.front().Start == 1250 &&
					saved.Events.front().End == 4750 && saved.Events.back().Text.get() == R"(Last {\i1}literal)" && saved.Events.back().End == 35999990 &&
					ReadBytes("ttxt-ui-v10.ttxt") == source10 && ReadBytes("ttxt-ui-v11.ttxt") == source11 && dialogs->decisions.empty(),
				"TTXT conversion lost pending fields, unrelated terminal sample or original XML bytes");
		std::size_t index = 0;
		for (auto const& line : saved.Events) {
			Require(line.GetEntryData() == expected_saved[index].GetEntryData(), "TTXT conversion changed an unrelated event field or order");
			++index;
		}
		editor->OpenPath(original_path);
		PumpCompletion();
		Pass("EditorTtxtIntakePreservesGuardedOwnerUntilAdoption");
	}

	void CompleteTxtOptions(bool accept) {
		auto *dialog = editor->GetTextImportOptionsDialog();
		Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening(), "The TXT options window is not open");
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		auto *button = accept ? dialog->GetAcceptButton() : dialog->GetCancelButton();
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
		Require(editor->CommandsBlocked() && !loader.IsLoading(), "TXT options released intake before native modal close completed");
		editor->OpenPath("viewport.ass");
		Require(!loader.IsLoading(), "A competing Open bypassed the pending TXT options transaction");
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		Require(!loader.IsLoading(), "TXT loading started before its modal close callback was dispatched");
		std::deque<agi::dispatch::Thunk> callbacks;
		{
			std::scoped_lock lock(pending_mutex);
			callbacks.swap(pending);
		}
		for (auto& callback : callbacks)
			callback();
		Require(!editor->GetTextImportOptionsDialog()->IsOpen() && loader.IsLoading() == accept,
				"TXT modal close did not complete the accepted or cancelled loader transition");
	}

	void PumpInteractiveCompletion() {
		PumpCompletion();
	}

	void EditorTxtOptionsCancelAndAcceptPreserveOwnerUntilAdoption() {
		agi::Options options("txt-ui-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		std::istringstream fixture_defaults{TxtOptionsDefaults};
		options.ConfigNext(fixture_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "txt-ui-profile");
		agi::MRUManager recent("txt-ui-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore = agi::make_scope_exit([&] {
			config::opt = previous_options;
			config::path = previous_paths;
			config::mru = previous_mru;
		});
		auto const original_path = ui_document.Path();
		WriteTxtFixture("txt-ui.txt");
		auto const bytes = ReadBytes("txt-ui.txt");
		recent.Add("Subtitle", "txt-old-mru.ass");
		auto const old_order = *recent.Get("Subtitle");
		SetBody("TXT old owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 5), TextPos(0, 1));
		editor->GetStartEditor()->SetText(L"invalid TXT timing");
		auto const revision = ui_document.Revision();
		auto const committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		std::vector<std::pair<int, std::string>> owned_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			owned_rows.emplace_back(line.Id, line.GetEntryData());
		auto retained = [&] {
			Require(ui_document.Path() == original_path && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed &&
						ui_document.IsModified() && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.ActiveRow() == active &&
						ui_document.SelectedRows() == selected && editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid TXT timing" &&
						editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 5) && editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 1),
					"TXT options changed the retained dirty owner, invalid draft, native caret, selection or history");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> actual;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				actual.emplace_back(line.Id, line.GetEntryData());
			Require(actual == owned_rows && *recent.Get("Subtitle") == old_order && ReadBytes("txt-ui.txt") == bytes,
					"Unadopted TXT changed row identities, MRU or source bytes");
		};
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("txt-ui.txt");
		auto *dialog = editor->GetTextImportOptionsDialog();
		Require(dialog && dialog->IsOpen() && !loader.IsLoading() && editor->CommandsBlocked() &&
					dialog->GetActorSeparator()->GetText() == L":" && dialog->GetCommentStarter()->GetText() == L"#" && !dialog->GetIncludeBlank()->GetSelected(),
				"Ordinary TXT Open did not seed and own the options transaction before loading");
		dialog->GetActorSeparator()->LoadTextAndClearUndoRedo(L"=");
		dialog->GetCommentStarter()->LoadTextAndClearUndoRedo(L"//");
		dialog->GetIncludeBlank()->SetSelected(true);
		editor->OpenPath("viewport.ass");
		Require(!loader.IsLoading(), "A competing Open bypassed the open TXT options transaction");
		retained();
		CompleteTxtOptions(false);
		retained();
		Require(!loader.IsLoading() && !editor->CommandsBlocked() && OPT_GET("Tool/Import/Text/Actor Separator")->GetString() == ":" &&
					OPT_GET("Tool/Import/Text/Comment Starter")->GetString() == "#" && !OPT_GET("Tool/Import/Text/Include Blank")->GetBool(),
				"Cancelled TXT options started loading or persisted an unaccepted preference");
		Pass("EditorTxtOptionsCancelPreservesDirtyDraftHistoryCaretMruAndConfig");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("txt-ui.txt");
		dialog = editor->GetTextImportOptionsDialog();
		Require(dialog && dialog->IsOpen() && dialog->GetActorSeparator()->GetText() == L":" &&
					dialog->GetCommentStarter()->GetText() == L"#" && !dialog->GetIncludeBlank()->GetSelected(),
				"Reopened TXT options retained cancelled draft preferences");
		dialog->GetActorSeparator()->LoadTextAndClearUndoRedo(L"=");
		dialog->GetCommentStarter()->LoadTextAndClearUndoRedo(L"//");
		dialog->GetIncludeBlank()->SetSelected(true);
		aegisub::gacui::smoke::CaptureWindow(*dialog->GetWindow(), "editor-txt-options.bmp");
		CompleteTxtOptions(true);
		Require(loader.IsLoading() && OPT_GET("Tool/Import/Text/Actor Separator")->GetString() == "=" &&
					OPT_GET("Tool/Import/Text/Comment Starter")->GetString() == "//" && OPT_GET("Tool/Import/Text/Include Blank")->GetBool(),
				"Accepted TXT options did not persist all three preferences and start the existing loader");
		WaitForCompletionPost();
		retained();
		PumpInteractiveCompletion();
		RequireTxtRows(*ui_document.ReadOnlyFile(), true);
		Require(ui_document.Path() == "txt-ui.txt" && !ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() &&
					!editor->HasDraft() && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{0} &&
					editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Exact && editor->GetStartEditor()->GetText() == L"0:00:00.000" &&
					editor->GetEndEditor()->GetText() == L"0:00:00.000" &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>({"txt-ui.txt", "txt-old-mru.ass"}),
				"Accepted TXT result did not atomically adopt its exact-time conversion-only owner and promote MRU");
		Pass("EditorTxtAcceptedOptionsPublishSnapshotOnlyAfterWorkerAdoption");

		std::vector<AssDialogue> expected(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		expected.front().Text = "Converted TXT pending Ω😀";
		expected.front().End = 2750;
		SetBody("Converted TXT pending Ω😀");
		editor->GetEndEditor()->SetText(L"0:00:02.750");
		dialogs->save_path = "txt-ui-converted.ass";
		Require(editor->Save() && ui_document.Path() == "txt-ui-converted.ass" && ui_document.CanSave() && !ui_document.IsModified() && !editor->HasDraft() &&
					dialogs->last_save_default_filename == "txt-ui.ass" && editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Ass &&
					editor->GetStartEditor()->GetText() == L"0:00:00.00" && editor->GetEndEditor()->GetText() == L"0:00:02.75",
				"TXT Save did not require ASS conversion, commit pending timing or switch timestamp precision");
		auto saved = ReadAssFileForCore("txt-ui-converted.ass", "UTF-8");
		Require(saved.Events.size() == expected.size() && ReadBytes("txt-ui.txt") == bytes && dialogs->decisions.empty(),
				"TXT UI conversion changed source bytes, row inventory or dirty-decision accounting");
		RequireAssConversionEventBytes("txt-ui-converted.ass", expected);
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
		Pass("EditorTxtSaveCommitsDraftThroughExplicitAssConversion");
	}

	void PumpLoadChoiceOpen() {
		auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) {
			Require(loader.IsLoading(), "MicroDVD loader retired before opening its required FPS choice");
			std::deque<agi::dispatch::Thunk> callbacks;
			{
				std::unique_lock lock(pending_mutex);
				Require(pending_cv.wait_until(lock, deadline, [&] { return !pending.empty(); }), "MicroDVD FPS request did not reach its owner before the total deadline");
				callbacks.swap(pending);
			}
			for (auto& callback : callbacks)
				callback();
			Require(std::chrono::steady_clock::now() <= deadline, "MicroDVD FPS request callbacks exceeded their total deadline");
		}
		Require(loader.IsLoading() && editor->GetLoadChoiceDialog()->GetWindow()->GetOpening(), "MicroDVD FPS dialog did not retain its waiting worker");
	}

	void CompleteLoadChoice(std::optional<int> selection) {
		auto *dialog = editor->GetLoadChoiceDialog();
		Require(dialog && dialog->IsOpen() && loader.IsLoading(), "MicroDVD FPS choice is not owned by a waiting loader");
		if (selection)
			dialog->GetChoices()->SetSelected(*selection, true);
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		auto *button = selection ? dialog->GetAcceptButton() : dialog->GetCancelButton();
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
		Require(loader.IsLoading() && editor->CommandsBlocked() && !ClosingEvent(), "Pending FPS modal close allowed competing owner replacement or shutdown");
		editor->OpenPath("viewport.ass");
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		std::deque<agi::dispatch::Thunk> callbacks;
		{
			std::scoped_lock lock(pending_mutex);
			callbacks.swap(pending);
		}
		for (auto& callback : callbacks)
			callback();
		Require(loader.IsLoading() && (!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()),
				"FPS close consumed a later worker publication or failed to finish its modal transaction");
	}

	void EditorMicroDvdChoicesPreserveOwnerAndCancelWaitingWorker() {
		agi::Options options("microdvd-ui-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "microdvd-ui-profile");
		agi::MRUManager recent("microdvd-ui-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		agi::vfr::Framerate video(20.);
		auto restore = agi::make_scope_exit([&] {
			editor->SetTimecodesCallback({});
			config::opt = previous_options;
			config::path = previous_paths;
			config::mru = previous_mru;
		});
		editor->SetTimecodesCallback([&] { return &video; });
		auto const original_path = ui_document.Path();
		WriteMicroDvdFixture("microdvd-ui.sub", false);
		auto const bytes = ReadBytes("microdvd-ui.sub");
		recent.Add("Subtitle", "microdvd-old-mru.ass");
		auto const old_order = *recent.Get("Subtitle");
		SetBody("MicroDVD dirty owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 6), TextPos(0, 1));
		editor->GetStartEditor()->SetText(L"invalid MicroDVD timing");
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		auto const errors_before = errors.size();
		std::vector<std::pair<int, std::string>> owned_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			owned_rows.emplace_back(line.Id, line.GetEntryData());
		options.Flush();
		auto const initial_config = ReadBytes("microdvd-ui-options.json");
		auto retained = [&] {
			Require(ui_document.Path() == original_path && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed &&
						ui_document.IsModified() && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.SelectedRows() == selected &&
						ui_document.ActiveRow() == active && editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid MicroDVD timing" &&
						editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 6) && editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 1),
					"MicroDVD FPS intake changed its retained dirty owner, timing draft, caret, selection or history");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> actual;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				actual.emplace_back(line.Id, line.GetEntryData());
			options.Flush();
			Require(actual == owned_rows && *recent.Get("Subtitle") == old_order && ReadBytes("microdvd-ui.sub") == bytes &&
						ReadBytes("microdvd-ui-options.json") == initial_config && errors.size() == errors_before,
					"MicroDVD FPS cancellation or pending publication changed row identities, MRU, source, full configuration or errors");
		};
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("microdvd-ui.sub");
		PumpLoadChoiceOpen();
		auto *dialog = editor->GetLoadChoiceDialog();
		Require(dialog->GetChoices()->GetItems().Count() == 12 && dialog->GetChoices()->GetSelectedItemIndex() == 0 &&
					dialog->GetChoices()->GetItems().Get(0)->GetText() == L"From video (20)" && editor->CommandsBlocked() && !ClosingEvent() &&
					dialogs->last_open_wildcard.find("*.sub") != std::string::npos,
				"Ordinary MicroDVD Open lost its video-first FPS choices, selected index or pending-owner guards");
		editor->OpenPath("viewport.ass");
		retained();
		CompleteLoadChoice(std::nullopt);
		retained();
		PumpInteractiveCompletion();
		retained();
		Pass("EditorMicroDvdFpsCancelPreservesDirtyDraftCaretHistoryMruAndFullConfig");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("microdvd-ui.sub");
		PumpLoadChoiceOpen();
		dialog = editor->GetLoadChoiceDialog();
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		editor->CancelLoad();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		PumpInteractiveCompletion();
		Require(!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen(), "Cancel Load left its FPS modal open after the worker retired");
		retained();
		Pass("EditorMicroDvdCancelLoadReleasesWaitingFpsWorkerAndModal");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath("microdvd-ui.sub");
		PumpLoadChoiceOpen();
		video = agi::vfr::Framerate(30.);
		aegisub::gacui::smoke::CaptureWindow(*editor->GetLoadChoiceDialog()->GetWindow(), "editor-microdvd-fps.bmp");
		CompleteLoadChoice(0);
		retained();
		PumpInteractiveCompletion();
		RequireMicroDvdRows(*ui_document.ReadOnlyFile(), {1225, 2475, 3725}, {2475, 3725, 4975});
		Require(ui_document.Path() == "microdvd-ui.sub" && !ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() &&
					!editor->HasDraft() && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{0} &&
					editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Exact && editor->GetStartEditor()->GetText() == L"0:00:01.225" &&
					editor->GetEndEditor()->GetText() == L"0:00:02.475" &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>({"microdvd-ui.sub", "microdvd-old-mru.ass"}),
				"Accepted MicroDVD FPS did not adopt the captured video rate, exact-time owner and MRU atomically");
		Pass("EditorMicroDvdAcceptedFpsPublishesCapturedVideoSnapshotOnlyAtAdoption");
		std::vector<AssDialogue> expected(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		expected.front().Text = "Converted MicroDVD pending Ω😀";
		expected.front().End = 3750;
		SetBody("Converted MicroDVD pending Ω😀");
		editor->GetEndEditor()->SetText(L"0:00:03.750");
		dialogs->save_path = "microdvd-ui-converted.ass";
		Require(editor->Save() && ui_document.Path() == "microdvd-ui-converted.ass" && ui_document.CanSave() && !ui_document.IsModified() && !editor->HasDraft() &&
					dialogs->last_save_default_filename == "microdvd-ui.ass" && editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Ass &&
					editor->GetStartEditor()->GetText() == L"0:00:01.23" && editor->GetEndEditor()->GetText() == L"0:00:03.75",
				"MicroDVD Save did not finish explicit ASS conversion, pending timing and timestamp precision transition");
		RequireAssConversionEventBytes("microdvd-ui-converted.ass", expected);
		Require(ReadBytes("microdvd-ui.sub") == bytes && dialogs->decisions.empty(), "MicroDVD conversion changed its source bytes or dirty-decision accounting");
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
		Pass("EditorMicroDvdSaveCommitsDraftThroughExplicitAssConversion");
	}

	void EditorMatroskaChoicesPreserveOwnerUntilExtractionAdoption() {
		agi::Options options("matroska-ui-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "matroska-ui-profile");
		agi::MRUManager recent("matroska-ui-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; config::mru = previous_mru; });
		OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(false);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(640);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(480);
		OPT_SET("Subtitle Format/SRT/Default Style Catalog")->SetString("");
		auto const original_path = ui_document.Path();
		auto const path = agi::fs::path("subtitle-intake/multi-ass-utf8.mkv");
		auto const bytes = ReadBytes(path);
		recent.Add("Subtitle", "matroska-old-mru.ass");
		auto const old_order = *recent.Get("Subtitle");
		SetBody("Matroska dirty owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 6), TextPos(0, 1));
		editor->GetStartEditor()->SetText(L"invalid Matroska timing");
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		auto expected_errors = errors.size();
		std::vector<std::pair<int, std::string>> owned_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			owned_rows.emplace_back(line.Id, line.GetEntryData());
		options.Flush();
		auto const initial_config = ReadBytes("matroska-ui-options.json");
		auto retained = [&] {
			Require(ui_document.Path() == original_path && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed &&
						ui_document.IsModified() && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.SelectedRows() == selected &&
						ui_document.ActiveRow() == active && editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid Matroska timing" &&
						editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 6) && editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 1),
					"Matroska intake changed the retained dirty owner, timing draft, native caret, selection or history");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> actual;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				actual.emplace_back(line.Id, line.GetEntryData());
			options.Flush();
			Require(actual == owned_rows && *recent.Get("Subtitle") == old_order && ReadBytes(path) == bytes &&
						ReadBytes("matroska-ui-options.json") == initial_config && errors.size() == expected_errors,
					"Unadopted Matroska changed row identities, MRU, source bytes, full configuration or error accounting");
		};
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open(path);
		PumpLoadChoiceOpen();
		auto *dialog = editor->GetLoadChoiceDialog();
		Require(dialog->GetChoices()->GetItems().Count() == 2 && dialog->GetChoices()->GetSelectedItemIndex() == 0 &&
					dialog->GetChoices()->GetItems().Get(0)->GetText() == L"1 (S_TEXT/ASS jpn): ASS review Ω" &&
					dialog->GetChoices()->GetItems().Get(1)->GetText() == L"2 (S_TEXT/UTF8 eng): UTF8 notes" && editor->CommandsBlocked() &&
					!ClosingEvent() && dialogs->last_open_wildcard.find("*.mkv") != std::string::npos &&
					dialogs->last_open_wildcard.find("*.mka") != std::string::npos && dialogs->last_open_wildcard.find("*.mks") != std::string::npos,
				"Ordinary Matroska Open lost ordered track labels, initial selection, supported extensions or owner gates");
		editor->OpenPath("viewport.ass");
		retained();
		CompleteLoadChoice(std::nullopt);
		retained();
		PumpInteractiveCompletion();
		retained();
		Pass("EditorMatroskaTrackCancelPreservesDirtyDraftCaretHistoryMruAndFullConfig");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath(path);
		PumpLoadChoiceOpen();
		dialog = editor->GetLoadChoiceDialog();
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		editor->CancelLoad();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		PumpInteractiveCompletion();
		Require(!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen(), "Matroska Cancel Load left its track modal open after worker retirement");
		retained();
		Pass("EditorMatroskaCancelLoadReleasesWaitingTrackWorkerAndModal");

		for (auto const *invalid : {"subtitle-intake/no-text.mka", "subtitle-intake/corrupt.mks"}) {
			dialogs->decisions.push_back(agi::InteractionResult::No);
			editor->OpenPath(invalid);
			PumpInteractiveCompletion();
			Require(errors.size() == expected_errors + 1 && !errors.back().empty(), "Unreadable Matroska did not surface exactly one explicit load failure");
			++expected_errors;
			retained();
		}
		Pass("EditorMatroskaNoTextAndCorruptFailuresPreserveDirtyOwnerAndReportErrors");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath(path);
		PumpLoadChoiceOpen();
		aegisub::gacui::smoke::CaptureWindow(*editor->GetLoadChoiceDialog()->GetWindow(), "editor-matroska-tracks.bmp");
		CompleteLoadChoice(0);
		retained();
		PumpInteractiveCompletion();
		RequireMatroskaAss(*ui_document.ReadOnlyFile());
		Require(ui_document.Path() == path && !ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() &&
					!editor->HasDraft() && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{0} &&
					editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Exact && editor->GetStartEditor()->GetText() == L"0:00:01.230" &&
					editor->GetEndEditor()->GetText() == L"0:00:03.450" &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>({path, "matroska-old-mru.ass"}),
				"Accepted Matroska ASS result did not atomically adopt embedded content, clean exact-time owner and MRU");
		Pass("EditorMatroskaAcceptedAssTrackPublishesOnlyAfterExtractionAdoption");

		std::vector<AssDialogue> expected(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		expected.front().Text = "Converted Matroska pending Ω😀";
		expected.front().End = 3750;
		SetBody("Converted Matroska pending Ω😀");
		editor->GetEndEditor()->SetText(L"0:00:03.750");
		dialogs->save_path = "matroska-ui-converted.ass";
		Require(editor->Save() && ui_document.Path() == "matroska-ui-converted.ass" && ui_document.CanSave() && !ui_document.IsModified() && !editor->HasDraft() &&
					dialogs->last_save_default_filename == "multi-ass-utf8.ass" && editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Ass &&
					editor->GetStartEditor()->GetText() == L"0:00:01.23" && editor->GetEndEditor()->GetText() == L"0:00:03.75",
				"Matroska Save did not finish explicit ASS conversion, pending timing and timestamp precision transition");
		RequireAssConversionEventBytes("matroska-ui-converted.ass", expected);
		auto saved = ReadAssFileForCore("matroska-ui-converted.ass", "UTF-8");
		Require(saved.Styles.size() == 2 && saved.Extradata.size() == 1 && saved.GetScriptInfo("UnknownField") == "retained embedded metadata" &&
					ReadBytes(path) == bytes && dialogs->decisions.empty(),
				"Matroska conversion changed source bytes, embedded metadata or dirty-decision accounting");
		Pass("EditorMatroskaSaveCommitsDraftThroughExplicitAssConversion");

		auto const ass_revision = ui_document.Revision();
		editor->OpenPath(path);
		PumpLoadChoiceOpen();
		CompleteLoadChoice(1);
		Require(ui_document.Path() == "matroska-ui-converted.ass" && ui_document.Revision() == ass_revision && ui_document.CanSave() &&
					!ui_document.IsModified() && ui_document.ActiveText() == "Converted Matroska pending Ω😀",
				"Accepted UTF8 track replaced its prior owner before extraction adoption");
		PumpInteractiveCompletion();
		RequireMatroskaUtf8(*ui_document.ReadOnlyFile());
		options.Flush();
		Require(ui_document.Path() == path && !ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !editor->HasDraft() &&
					editor->GetStartEditor()->GetText() == L"0:00:00.125" && editor->GetEndEditor()->GetText() == L"0:00:01.875" &&
					ui_document.ReadOnlyFile()->GetScriptInfo("PlayResX") == "640" && ui_document.ReadOnlyFile()->GetScriptInfo("PlayResY") == "480" &&
					ui_document.ReadOnlyFile()->Styles.size() == 1 && ui_document.ReadOnlyFile()->Styles.front().font == "Arial" &&
					ui_document.ReadOnlyFile()->Styles.front().fontsize == 48 && ReadBytes(path) == bytes &&
					ReadBytes("matroska-ui-options.json") == initial_config && errors.size() == expected_errors,
				"UTF8 Matroska adoption retained ASS state, lost fractional packet time, changed full config or mutated source bytes");
		Pass("EditorMatroskaUtf8TrackAdoptsOwnDefaultsAndExactPacketMilliseconds");
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
	}

	void EditorCharsetCommandPickerCancelDoesNotLoad() {
		agi::Options options("charset-picker-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "charset-picker-profile");
		agi::MRUManager recent("charset-picker-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto previous_open_path = std::exchange(dialogs->open_path, {});
		auto restore = agi::make_scope_exit([&] {
			config::opt = previous_options;
			config::path = previous_paths;
			config::mru = previous_mru;
			dialogs->open_path = previous_open_path;
		});
		auto const path = ui_document.Path();
		auto const revision = ui_document.Revision();
		auto const requests = dialogs->open_requests;
		Require(editor->ExecuteCommand("subtitle/open/charset"), "The explicit subtitle/open/charset command is not registered");
		Require(editor->QueryCommand("subtitle/open/charset").exists && editor->QueryCommand("subtitle/open/charset").enabled &&
					dialogs->open_requests == requests + 1 && !loader.IsLoading() &&
					(!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) &&
					ui_document.Path() == path && ui_document.Revision() == revision && dialogs->decisions.empty(),
				"Cancelled explicit-charset file picker requested encoding, started loading or changed its owner");
		Pass("EditorCharsetCommandPickerCancelDoesNotLoadOrRequestEncoding");
		Require(OPT_GET("App/Auto/Backup")->GetBool() && config::path == &paths, "Explicit charset fixture must keep enabled source backup with its real Path owner");
		auto const legacy_ass = agi::fs::path("charset-intake/legacy-windows1252.ass");
		auto const legacy_ssa = agi::fs::path("charset-intake/legacy-windows1252.ssa");
		auto const utf16_srt = agi::fs::path("charset-intake/utf16le-no-bom.srt");
		auto const ass_bytes = ReadBytes(legacy_ass), ssa_bytes = ReadBytes(legacy_ssa), srt_bytes = ReadBytes(utf16_srt);
		recent.Add("Subtitle", "charset-old-mru.ass");
		auto const old_order = *recent.Get("Subtitle");
		SetBody("Charset retained owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 6), TextPos(0, 1));
		editor->GetStartEditor()->SetText(L"invalid charset timing");
		auto const dirty_revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		auto expected_errors = errors.size();
		std::vector<std::pair<int, std::string>> owned_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			owned_rows.emplace_back(line.Id, line.GetEntryData());
		options.Flush();
		auto const initial_config = ReadBytes("charset-picker-options.json");
		auto retained = [&] {
			Require(ui_document.Path() == path && ui_document.Revision() == dirty_revision && ui_document.CommittedRevision() == committed &&
						ui_document.IsModified() && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.SelectedRows() == selected &&
						ui_document.ActiveRow() == active && editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid charset timing" &&
						editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 6) && editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 1),
					"Explicit charset intake changed the retained dirty owner, draft, native caret, selection or history");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> actual;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				actual.emplace_back(line.Id, line.GetEntryData());
			options.Flush();
			Require(actual == owned_rows && *recent.Get("Subtitle") == old_order && ReadBytes(legacy_ass) == ass_bytes &&
						ReadBytes(legacy_ssa) == ssa_bytes && ReadBytes(utf16_srt) == srt_bytes && errors.size() == expected_errors &&
						ReadBytes("charset-picker-options.json") == initial_config,
					"Unadopted charset intake changed row identities, MRU, source bytes, errors or full configuration");
		};
		auto begin_explicit = [&](agi::fs::path const& source, bool discard = true) {
			dialogs->open_path = source;
			if (discard)
				dialogs->decisions.push_back(agi::InteractionResult::No);
			Require(editor->ExecuteCommand("subtitle/open/charset"), "Explicit charset command disappeared during a continuous intake session");
		};
		auto require_dialog = [&] {
			auto *dialog = editor->GetLoadChoiceDialog();
			auto const& supported = agi::charset::GetEncodingsList<std::vector<std::string>>();
			Require(dialog && dialog->IsOpen() && dialog->GetChoices()->GetItems().Count() == static_cast<vl::vint>(supported.size()) &&
						dialog->GetChoices()->GetSelectedItemIndex() == 0 && dialog->GetChoices()->GetItems().Get(0)->GetText() == L"Local" &&
						!editor->QueryCommand("subtitle/open/charset").enabled && !ClosingEvent(),
					"Explicit charset dialog omitted supported encodings, lost Local default or released pending owner/shutdown gates");
			for (std::size_t index = 0; index < supported.size(); ++index)
				Require(dialog->GetChoices()->GetItems().Get(static_cast<vl::vint>(index))->GetText() == ToGac(supported[index]),
						"Explicit charset dialog changed complete supported-list labels or order");
			auto const separator = dialogs->last_open_wildcard.find('|');
			Require(separator != std::string::npos && dialogs->last_open_wildcard.substr(separator + 1) == "*.ass;*.ssa;*.srt;*.txt;*.sub",
					"Explicit charset file picker advertised unsupported subtitle formats");
		};

		dialogs->open_path = legacy_ass;
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Require(editor->ExecuteCommand("subtitle/open/charset") && !loader.IsLoading() &&
					(!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) && dialogs->decisions.empty(),
				"Dirty Cancel started the explicit charset reader or opened its encoding prompt");
		retained();
		Pass("EditorCharsetDirtyCancelPreservesOwnerWithoutEncodingPrompt");
		for (auto const *unsupported : {"ttxt-ui-v10.ttxt", "subtitle-intake/multi-ass-utf8.mkv"}) {
			begin_explicit(unsupported);
			Require(!loader.IsLoading() && (!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) &&
						(!editor->GetTextImportOptionsDialog() || !editor->GetTextImportOptionsDialog()->IsOpen()) && errors.size() == expected_errors + 1,
					"Unsupported explicit charset path requested text/track options, started loading or failed to report rejection");
			++expected_errors;
			retained();
		}
		Pass("EditorCharsetUnsupportedTtxtAndMatroskaRejectBeforeAnyImportPrompt");

		begin_explicit(legacy_ass);
		PumpLoadChoiceOpen();
		require_dialog();
		auto const blocked_requests = dialogs->open_requests;
		Require(editor->ExecuteCommand("subtitle/open/charset") && dialogs->open_requests == blocked_requests,
				"A competing explicit charset command reopened the picker while the current choice owned the loader");
		editor->OpenPath("viewport.ass");
		retained();
		CompleteLoadChoice(std::nullopt);
		retained();
		PumpInteractiveCompletion();
		retained();
		Pass("EditorCharsetChoiceCancelPreservesDirtyDraftCaretHistoryMruAndFullConfig");

		begin_explicit(legacy_ass);
		PumpLoadChoiceOpen();
		auto *dialog = editor->GetLoadChoiceDialog();
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		editor->CancelLoad();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		PumpInteractiveCompletion();
		Require(!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen(), "Cancel Load left the charset modal open after its waiting worker retired");
		retained();
		Pass("EditorCharsetCancelLoadReleasesWaitingWorkerAndModal");

		begin_explicit(legacy_ass);
		PumpLoadChoiceOpen();
		CompleteLoadChoice(CharsetChoiceIndex("English (US-ASCII)"));
		retained();
		PumpInteractiveCompletion();
		Require(errors.size() == expected_errors + 1 && !errors.back().empty(), "Wrong explicit ASCII choice did not surface one conversion error");
		++expected_errors;
		retained();
		Pass("EditorCharsetConversionFailureRetainsDirtyOwnerAndReportsError");

		begin_explicit(legacy_ass);
		PumpLoadChoiceOpen();
		require_dialog();
		aegisub::gacui::smoke::CaptureWindow(*editor->GetLoadChoiceDialog()->GetWindow(), "editor-charset-choices.bmp");
		CompleteLoadChoice(CharsetChoiceIndex("Western (Windows-1252)"));
		retained();
		PumpInteractiveCompletion();
		RequireCharsetAss(*ui_document.ReadOnlyFile());
		Require(ui_document.Path() == legacy_ass && ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() &&
					!editor->HasDraft() && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{0} &&
					editor->GetStartEditor()->GetText() == L"0:00:01.23" && editor->GetEndEditor()->GetText() == L"0:00:03.45" &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>({legacy_ass, "charset-old-mru.ass"}) &&
					ReadBytes(paths.Decode("?user/autoback") / "legacy-windows1252.ORIGINAL.ass") == ass_bytes && ReadBytes(legacy_ass) == ass_bytes,
				"Selected ASS charset did not atomically adopt decoded content, normal precision/MRU or exact original-byte backup");
		std::vector<AssDialogue> expected(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		expected.front().Text = "Converted charset pending Ω😀";
		expected.front().End = 3750;
		SetBody("Converted charset pending Ω😀");
		editor->GetEndEditor()->SetText(L"0:00:03.75");
		dialogs->save_path = "charset-ui-converted.ass";
		Click(EditorAction::SaveAs);
		Require(ui_document.Path() == "charset-ui-converted.ass" && ui_document.CanSave() && !ui_document.IsModified() && !editor->HasDraft() &&
					ReadBytes(legacy_ass) == ass_bytes,
				"Explicit decoded ASS SaveAs failed to commit its draft or modified the legacy source");
		RequireAssConversionEventBytes("charset-ui-converted.ass", expected);
		Pass("EditorCharsetAcceptedAssAdoptsOnlyAtPublicationAndPreservesOriginalByteBackup");

		begin_explicit(legacy_ssa, false);
		PumpLoadChoiceOpen();
		CompleteLoadChoice(CharsetChoiceIndex("Western (Windows-1252)"));
		PumpInteractiveCompletion();
		RequireCharsetAss(*ui_document.ReadOnlyFile(), true);
		Require(ui_document.Path() == legacy_ssa && !ui_document.CanSave() && !ui_document.IsModified() &&
					!std::filesystem::exists(paths.Decode("?user/autoback") / "legacy-windows1252.ORIGINAL.ssa") && ReadBytes(legacy_ssa) == ssa_bytes,
				"Explicit SSA charset load changed its conversion-only contract, original bytes or writerless-source backup boundary");
		begin_explicit(utf16_srt, false);
		PumpLoadChoiceOpen();
		CompleteLoadChoice(CharsetChoiceIndex("Unicode (UTF-16LE)"));
		PumpInteractiveCompletion();
		RequireCharsetSrt(*ui_document.ReadOnlyFile());
		Require(ui_document.Path() == utf16_srt && ui_document.CanSave() && !ui_document.IsModified() && !editor->HasDraft() &&
					editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Exact && editor->GetStartEditor()->GetText() == L"0:00:00.125" &&
					editor->GetEndEditor()->GetText() == L"0:00:01.875" && ReadBytes(legacy_ssa) == ssa_bytes && ReadBytes(utf16_srt) == srt_bytes,
				"Explicit BOM-less UTF16LE SRT import lost literal text, raw milliseconds or source format boundaries");
		std::vector<AssDialogue> const srt_expected(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		dialogs->save_path = "charset-ui-srt-converted.ass";
		Require(editor->Save(true) && ui_document.Path() == "charset-ui-srt-converted.ass" && ui_document.CanSave() && !ui_document.IsModified() &&
					ReadBytes(utf16_srt) == srt_bytes,
				"Explicit SRT decoding failed the requested ASS SaveAs or changed original UTF16 bytes");
		RequireAssConversionEventBytes("charset-ui-srt-converted.ass", srt_expected);
		Pass("EditorCharsetExplicitSsaAndBomlessUtf16SrtPreserveMetadataTimingAndConversion");

		Open("charset-intake/utf8-bom.srt");
		PumpInteractiveCompletion();
		RequireCharsetSrt(*ui_document.ReadOnlyFile());
		editor->OpenPath("charset-intake/source.ass");
		PumpInteractiveCompletion();
		RequireCharsetAss(*ui_document.ReadOnlyFile());
		auto const recent_path = recent.GetEntry("Subtitle", 1);
		Require(recent_path == "charset-intake/utf8-bom.srt", "Charset isolation sequence did not retain the intended ordinary Recent entry");
		editor->OpenPath(recent_path);
		PumpInteractiveCompletion();
		RequireCharsetSrt(*ui_document.ReadOnlyFile());
		options.Flush();
		Require(ui_document.Path() == recent_path && (!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) &&
					ReadBytes("charset-picker-options.json") == initial_config && errors.size() == expected_errors && dialogs->decisions.empty() &&
					ReadBytes(legacy_ass) == ass_bytes && ReadBytes(legacy_ssa) == ssa_bytes && ReadBytes(utf16_srt) == srt_bytes,
				"Explicit charset choice leaked into ordinary UTF8/BOM Open or Recent, persisted config, or changed source bytes");
		editor->OpenPath(path);
		PumpInteractiveCompletion();
		Pass("EditorCharsetOverrideDoesNotLeakIntoOrdinaryOpenRecentOrConfiguration");
	}

	void CompleteFrontendCharsetChoice(std::optional<int> selection) {
		auto *dialog = editor->GetLoadChoiceDialog();
		Require(dialog && dialog->IsOpen() && !loader.IsLoading(), "Frontend charset close requires its modal before any worker");
		if (selection) dialog->GetChoices()->SetSelected(*selection, true);
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		auto *button = selection ? dialog->GetAcceptButton() : dialog->GetCancelButton();
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
		Require(editor->CommandsBlocked() && !ClosingEvent() && !loader.IsLoading(), "Pending frontend charset close released its owner or started a worker");
		editor->OpenPath("viewport.ass");
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		std::deque<agi::dispatch::Thunk> callbacks;
		{
			std::scoped_lock lock(pending_mutex);
			callbacks.swap(pending);
		}
		for (auto& callback : callbacks) callback();
		Require(!loader.IsLoading() && (!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()),
				"Frontend charset completion retained its modal or prematurely started a reader");
	}

	void EditorExplicitTxtCharsetPrecedesOptionsAndWorker() {
		agi::Options options("charset-txt-red-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "charset-txt-red-profile");
		agi::MRUManager recent("charset-txt-red-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; config::mru = previous_mru; });
		WriteTxtFixture("charset-txt-red.txt");
		auto const bytes = ReadBytes("charset-txt-red.txt");
		auto const path = ui_document.Path();
		auto const revision = ui_document.Revision();
		auto const old_errors = errors.size();
		recent.Add("Subtitle", "charset-txt-red-old.ass");
		auto const old_order = *recent.Get("Subtitle");
		options.Flush();
		auto const config_bytes = ReadBytes("charset-txt-red-options.json");
		editor->OpenPath("charset-txt-red.txt", true);
		auto *dialog = editor->GetLoadChoiceDialog();
		Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening() && !loader.IsLoading() &&
					(!editor->GetTextImportOptionsDialog() || !editor->GetTextImportOptionsDialog()->IsOpen()) &&
					dialog->GetChoices()->GetItems().Get(0)->GetText() == L"Local" && editor->CommandsBlocked() && errors.size() == old_errors,
				"Explicit TXT intake did not show charset before text options or starting any reader worker");
		Require(ui_document.Path() == path && ui_document.Revision() == revision && *recent.Get("Subtitle") == old_order,
				"Explicit TXT charset selection changed its unadopted owner or MRU");
		CompleteFrontendCharsetChoice(std::nullopt);
		options.Flush();
		Require((!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) && !loader.IsLoading() && (!editor->GetTextImportOptionsDialog() || !editor->GetTextImportOptionsDialog()->IsOpen()) &&
					ui_document.Path() == path && ui_document.Revision() == revision && *recent.Get("Subtitle") == old_order && errors.size() == old_errors &&
					ReadBytes("charset-txt-red.txt") == bytes && ReadBytes("charset-txt-red-options.json") == config_bytes,
				"Cancelled pre-worker TXT charset changed options, configuration, source bytes or its old owner");
		Pass("EditorExplicitTxtCharsetPrecedesOptionsAndWorkerAndCancelsWithoutMutation");
		AssStyleStorage catalog;
		catalog.LoadCatalog("CharsetTxtUi");
		catalog.clear();
		auto style = std::make_unique<AssStyle>();
		style->font = "TXT Charset UI Snapshot Sans";
		style->fontsize = 37;
		style->Margin = {13, 24, 35};
		style->UpdateData();
		catalog.push_back(std::move(style));
		catalog.Save();
		OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(false);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(901);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(507);
		OPT_SET("Subtitle Format/TXT/Default Style Catalog")->SetString("CharsetTxtUi");
		OPT_SET("Tool/Import/Text/Actor Separator")->SetString("=");
		OPT_SET("Tool/Import/Text/Comment Starter")->SetString("!!");
		OPT_SET("Tool/Import/Text/Include Blank")->SetBool(true);
		options.Flush();
		auto const accepted_config = ReadBytes("charset-txt-red-options.json");
		OPT_SET("Tool/Import/Text/Actor Separator")->SetString(":");
		OPT_SET("Tool/Import/Text/Comment Starter")->SetString("#");
		OPT_SET("Tool/Import/Text/Include Blank")->SetBool(false);
		options.Flush();
		auto expected_config = ReadBytes("charset-txt-red-options.json");
		auto const legacy = agi::fs::path("charset-intake/legacy-windows1252.txt");
		auto const legacy_bytes = ReadBytes(legacy);
		SetBody("TXT charset retained dirty owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 6), TextPos(0, 1));
		editor->GetStartEditor()->SetText(L"invalid explicit TXT timing");
		auto const dirty_revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		std::vector<std::pair<int, std::string>> owned_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events) owned_rows.emplace_back(line.Id, line.GetEntryData());
		auto expected_errors = errors.size();
		auto retained = [&] {
			Require(ui_document.Path() == path && ui_document.Revision() == dirty_revision && ui_document.CommittedRevision() == committed &&
						ui_document.IsModified() && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.SelectedRows() == selected && ui_document.ActiveRow() == active &&
						editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid explicit TXT timing" &&
						editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 6) && editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 1),
					"TXT charset/options changed its dirty owner, draft, history, selection or native caret before adoption");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> actual;
			for (auto const& line : ui_document.ReadOnlyFile()->Events) actual.emplace_back(line.Id, line.GetEntryData());
			options.Flush();
			Require(actual == owned_rows && *recent.Get("Subtitle") == old_order && errors.size() == expected_errors &&
						ReadBytes(legacy) == legacy_bytes && ReadBytes("charset-txt-red-options.json") == expected_config,
					"Unadopted explicit TXT changed row identities, MRU, source, errors or unaccepted import defaults");
		};
		auto begin = [&] { dialogs->decisions.push_back(agi::InteractionResult::No); editor->OpenPath(legacy, true); };
		auto fill_options = [&] {
			auto *text = editor->GetTextImportOptionsDialog();
			Require(text && text->IsOpen() && !loader.IsLoading(), "Selected TXT charset did not move directly into options before worker start");
			text->GetActorSeparator()->LoadTextAndClearUndoRedo(L"=");
			text->GetCommentStarter()->LoadTextAndClearUndoRedo(L"!!");
			text->GetIncludeBlank()->SetSelected(true);
		};
		dialogs->open_path.clear();
		Require(editor->ExecuteCommand("subtitle/open/charset") && !loader.IsLoading() && dialogs->decisions.empty(), "Cancelled TXT filename picker started intake or prompted for dirty edits");
		retained();
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		editor->OpenPath(legacy, true);
		Require(!loader.IsLoading() && (!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()), "Dirty TXT Cancel opened charset or started work");
		retained();
		begin();
		CompleteFrontendCharsetChoice(std::nullopt);
		retained();
		begin();
		CompleteFrontendCharsetChoice(CharsetChoiceIndex("Western (Windows-1252)"));
		fill_options();
		CompleteTxtOptions(false);
		retained();
		Pass("EditorExplicitTxtFilenameDirtyCharsetAndOptionsCancellationRetainOwnerAndDefaults");
		begin();
		CompleteFrontendCharsetChoice(CharsetChoiceIndex("English (US-ASCII)"));
		fill_options();
		CompleteTxtOptions(true);
		expected_config = accepted_config;
		retained();
		PumpInteractiveCompletion();
		Require(errors.size() == expected_errors + 1 && !errors.back().empty(), "Wrong TXT charset did not report its strict conversion failure");
		++expected_errors;
		retained();
		Pass("EditorExplicitTxtConversionFailureRetainsOwnerButKeepsAcceptedImportDefaults");
		begin();
		CompleteFrontendCharsetChoice(CharsetChoiceIndex("Western (Windows-1252)"));
		fill_options();
		CompleteTxtOptions(true);
		WaitForCompletionPost();
		retained();
		PumpInteractiveCompletion();
		RequireExplicitCharsetTxtRows(*ui_document.ReadOnlyFile());
		Require(ui_document.Path() == legacy && !ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() &&
					!editor->HasDraft() && ui_document.ReadOnlyFile()->GetScriptInfo("PlayResX") == "901" && ui_document.ReadOnlyFile()->GetScriptInfo("PlayResY") == "507" &&
					ui_document.ReadOnlyFile()->Styles.size() == 1 && ui_document.ReadOnlyFile()->Styles.front().font == "TXT Charset UI Snapshot Sans" &&
					ui_document.ReadOnlyFile()->Styles.front().fontsize == 37 && ui_document.ReadOnlyFile()->Styles.front().Margin == std::array<int, 3>{13, 24, 35} &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>({legacy, "charset-txt-red-old.ass"}),
				"Explicit TXT did not adopt its owned style/resolution seed, clean conversion-only owner and MRU atomically");
		std::vector<AssDialogue> converted(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		converted.front().Text = "Converted explicit TXT Ω😀";
		converted.front().End = 2750;
		SetBody("Converted explicit TXT Ω😀");
		editor->GetEndEditor()->SetText(L"0:00:02.750");
		dialogs->save_path = "charset-txt-converted.ass";
		Require(editor->Save() && ui_document.Path() == "charset-txt-converted.ass" && ui_document.CanSave() && !editor->HasDraft() && !ui_document.IsModified() &&
					ReadBytes(legacy) == legacy_bytes,
				"Explicit TXT ASS conversion failed to commit its draft or changed source bytes");
		RequireAssConversionEventBytes("charset-txt-converted.ass", converted);
		Pass("EditorExplicitTxtCharsetAndOptionsPublishOwnedSeedThenConvertWithoutChangingSource");
		Open("charset-intake/utf8-bom.txt");
		Require((!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) && editor->GetTextImportOptionsDialog()->IsOpen() && !loader.IsLoading(),
				"Ordinary TXT Open inherited explicit charset instead of its own options/default detection");
		CompleteTxtOptions(true);
		PumpInteractiveCompletion();
		RequireExplicitCharsetTxtRows(*ui_document.ReadOnlyFile());
		editor->OpenPath(path);
		PumpInteractiveCompletion();
		auto const recent_path = recent.GetEntry("Subtitle", 1);
		Require(recent_path == "charset-intake/utf8-bom.txt", "TXT ordinary Recent witness did not preserve its intended path");
		editor->OpenPath(recent_path);
		Require((!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) && editor->GetTextImportOptionsDialog()->IsOpen(), "Recent TXT inherited explicit charset choice");
		CompleteTxtOptions(true);
		PumpInteractiveCompletion();
		RequireExplicitCharsetTxtRows(*ui_document.ReadOnlyFile());
		options.Flush();
		Require(ReadBytes("charset-txt-red-options.json") == accepted_config && ReadBytes(legacy) == legacy_bytes && dialogs->decisions.empty(),
				"TXT explicit encoding leaked into ordinary Open/Recent configuration or altered source bytes");
		editor->OpenPath(path);
		PumpInteractiveCompletion();
		Pass("EditorExplicitTxtCharsetDoesNotLeakIntoOrdinaryOpenOrRecentOptions");
	}

	void EditorExplicitSubCharsetPrecedesOwnedFpsAndHeaderImport() {
		agi::Options options("charset-sub-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "charset-sub-profile");
		agi::MRUManager recent("charset-sub-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		agi::vfr::Framerate video(20.);
		auto restore = agi::make_scope_exit([&] { editor->SetTimecodesCallback({}); config::opt = previous_options; config::path = previous_paths; config::mru = previous_mru; });
		editor->SetTimecodesCallback([&] { return &video; });
		AssStyleStorage catalog;
		catalog.LoadCatalog("CharsetSubUi");
		catalog.clear();
		auto style = std::make_unique<AssStyle>();
		style->font = "SUB Charset Snapshot Sans";
		style->fontsize = 37;
		style->Margin = {13, 24, 35};
		style->UpdateData();
		catalog.push_back(std::move(style));
		catalog.Save();
		OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(false);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(901);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(507);
		OPT_SET("Subtitle Format/MicroDVD/Default Style Catalog")->SetString("CharsetSubUi");
		auto const original_path = ui_document.Path();
		auto const plain = agi::fs::path("charset-intake/legacy-windows1252-no-header.sub"), embedded = agi::fs::path("charset-intake/legacy-windows1252-embedded.sub");
		auto const plain_bytes = ReadBytes(plain), embedded_bytes = ReadBytes(embedded);
		recent.Add("Subtitle", "charset-sub-old.ass");
		auto const old_order = *recent.Get("Subtitle");
		SetBody("SUB charset dirty owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 6), TextPos(0, 1));
		editor->GetStartEditor()->SetText(L"invalid explicit SUB timing");
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		std::vector<std::pair<int, std::string>> owned_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events) owned_rows.emplace_back(line.Id, line.GetEntryData());
		auto const old_errors = errors.size();
		options.Flush();
		auto expected_config = ReadBytes("charset-sub-options.json");
		auto retained = [&] {
			Require(ui_document.Path() == original_path && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed &&
						ui_document.IsModified() && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.SelectedRows() == selected && ui_document.ActiveRow() == active && editor->HasDraft() &&
						editor->GetStartEditor()->GetText() == L"invalid explicit SUB timing" && editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 6) &&
						editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 1),
					"MicroDVD charset/FPS changed its retained owner, draft, native caret or history");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> actual;
			for (auto const& line : ui_document.ReadOnlyFile()->Events) actual.emplace_back(line.Id, line.GetEntryData());
			options.Flush();
			Require(actual == owned_rows && *recent.Get("Subtitle") == old_order && errors.size() == old_errors && ReadBytes(plain) == plain_bytes &&
						ReadBytes(embedded) == embedded_bytes && ReadBytes("charset-sub-options.json") == expected_config,
					"Unadopted MicroDVD charset/FPS changed row identity, MRU, source bytes, errors or full config");
		};
		auto begin = [&] {
			dialogs->decisions.push_back(agi::InteractionResult::No);
			editor->OpenPath(plain, true);
			PumpLoadChoiceOpen();
			Require(editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Get(0)->GetText() == L"Local",
					"Explicit MicroDVD asked for FPS before decoding charset");
		};
		begin();
		retained();
		CompleteLoadChoice(std::nullopt);
		PumpInteractiveCompletion();
		retained();
		begin();
		CompleteLoadChoice(CharsetChoiceIndex("Western (Windows-1252)"));
		PumpLoadChoiceOpen();
		Require(editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Count() == 12 &&
					editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Get(0)->GetText() == L"From video (20)",
				"Accepted MicroDVD charset did not reach the owned current-video FPS stage");
		CompleteLoadChoice(std::nullopt);
		PumpInteractiveCompletion();
		retained();
		Pass("EditorExplicitSubCharsetAndFpsCancellationPreserveDirtyOwnerAndConfiguration");
		begin();
		video = agi::vfr::Framerate(30.);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(1600);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(900);
		OPT_SET("Subtitle Format/MicroDVD/Default Style Catalog")->SetString("");
		catalog[0]->font = "Changed SUB Catalog Sans";
		catalog[0]->fontsize = 99;
		catalog[0]->UpdateData();
		catalog.Save();
		options.Flush();
		expected_config = ReadBytes("charset-sub-options.json");
		CompleteLoadChoice(CharsetChoiceIndex("Western (Windows-1252)"));
		PumpLoadChoiceOpen();
		Require(editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Get(0)->GetText() == L"From video (20)",
				"Prompt-mode MicroDVD re-read changed video FPS instead of the owner snapshot captured before charset");
		CompleteLoadChoice(0);
		retained();
		PumpInteractiveCompletion();
		RequireExplicitCharsetSubRows(*ui_document.ReadOnlyFile(), {1225, 2475, 3725, 4975}, {2475, 3725, 4975, 6225});
		Require(ui_document.Path() == plain && !ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !editor->HasDraft() &&
					ui_document.ReadOnlyFile()->GetScriptInfo("PlayResX") == "901" && ui_document.ReadOnlyFile()->GetScriptInfo("PlayResY") == "507" &&
					ui_document.ReadOnlyFile()->Styles.size() == 1 && ui_document.ReadOnlyFile()->Styles.front().font == "SUB Charset Snapshot Sans" &&
					ui_document.ReadOnlyFile()->Styles.front().fontsize == 37 && ui_document.ReadOnlyFile()->Styles.front().Margin == std::array<int, 3>{13, 24, 35} &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>({plain, "charset-sub-old.ass"}),
				"Explicit MicroDVD did not adopt captured FPS/catalog contents/resolution and clean MRU only at publication");
		std::vector<AssDialogue> const converted(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		dialogs->save_path = "charset-sub-converted.ass";
		Require(editor->Save() && ui_document.Path() == "charset-sub-converted.ass" && ui_document.CanSave() && !ui_document.IsModified() && ReadBytes(plain) == plain_bytes,
				"Explicit MicroDVD ASS conversion changed source bytes or failed its checkpoint");
		RequireAssConversionEventBytes("charset-sub-converted.ass", converted);
		Pass("EditorExplicitSubPublishesOwnedVideoAndCatalogSnapshotThenConvertsWithoutSourceMutation");
		editor->OpenPath(embedded, true);
		PumpLoadChoiceOpen();
		Require(editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Get(0)->GetText() == L"Local", "Embedded MicroDVD skipped explicit charset selection");
		CompleteLoadChoice(CharsetChoiceIndex("Western (Windows-1252)"));
		PumpInteractiveCompletion();
		RequireExplicitCharsetSubRows(*ui_document.ReadOnlyFile(), {980, 1980, 2980, 3980}, {1980, 2980, 3980, 4980});
		Require(ui_document.Path() == embedded && (!editor->GetLoadChoiceDialog() || !editor->GetLoadChoiceDialog()->IsOpen()) && !ui_document.CanSave(),
				"Embedded MicroDVD FPS did not override captured video or unnecessarily retained a second prompt");
		video = agi::vfr::Framerate(25.);
		Open("charset-intake/utf8-bom-no-header.sub");
		PumpLoadChoiceOpen();
		Require(editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Get(0)->GetText() == L"From video (25)",
				"Ordinary UTF8-BOM MicroDVD inherited explicit charset or stale video FPS");
		CompleteLoadChoice(0);
		PumpInteractiveCompletion();
		RequireExplicitCharsetSubRows(*ui_document.ReadOnlyFile(), {980, 1980, 2980, 3980}, {1980, 2980, 3980, 4980});
		options.Flush();
		Require(ReadBytes("charset-sub-options.json") == expected_config && ReadBytes(plain) == plain_bytes && ReadBytes(embedded) == embedded_bytes && dialogs->decisions.empty(),
				"MicroDVD explicit charset persisted a global override or changed source/config during ordinary intake");
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
		Pass("EditorExplicitSubEmbeddedHeaderAndOrdinaryBomIntakeKeepIndependentFpsAndEncodingPolicies");
	}

	void CompleteInputChoice(std::optional<int> selection, int cancel_mode = 0) {
		auto *dialog = editor->GetInputChoiceDialog();
		Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening() && !loader.IsLoading(), "Dropped-path completion requires its owned pre-reader dialog");
		PumpRecoveryCallbacks();
		if (selection)
			dialog->GetChoices()->SetSelected(*selection, true);
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		if (cancel_mode == 1)
			aegisub::gacui::smoke::OwnedKeyIo(*dialog->GetWindow()).Run(L"!KeyPress:Esc");
		else if (cancel_mode == 2)
			dialog->GetWindow()->Close();
		else {
			auto *button = selection ? dialog->GetAcceptButton() : dialog->GetCancelButton();
			Require(button->GetEnabled(), "The requested dropped-path completion button is disabled");
			GuiEventArgs event(button->GetBoundsComposition());
			button->Clicked.Execute(event);
		}
		Require(editor->CommandsBlocked() && editor->HasBlockingInteraction() && !loader.IsLoading() && !editor->RequestClose() && !editor->QueryCommand("subtitle/save").enabled,
				"Pending dropped-path completion released its gate or allowed save, loading or shutdown");
		editor->OpenPaths({"viewport.ass", "ui.ass"});
		editor->OpenPath("viewport.ass");
		Require(editor->GetInputChoiceDialog() == dialog && !loader.IsLoading(), "Competing intake replaced a pending dropped-path chooser");
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		PumpRecoveryCallbacks();
		Require(!editor->GetInputChoiceDialog() || !editor->GetInputChoiceDialog()->IsOpen(), "Dropped-path completion retained its chooser transaction");
	}

	void EditorDroppedPathsChooseBeforeGuardAndRetainOwner() {
		agi::Options options("drop-ui-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "drop-ui-profile");
		agi::MRUManager recent("drop-ui-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; config::mru = previous_mru; });
		auto const original_path = ui_document.Path();
		std::filesystem::create_directories("drop-ui/first");
		std::filesystem::create_directories("drop-ui/second");
		WriteFixture("drop-ui/first/shared.ass");
		WriteFixture("drop-ui/second/shared.ass");
		auto second_bytes = ReadBytes("drop-ui/second/shared.ass");
		second_bytes.replace(second_bytes.find("Editable 字幕 fixture"), std::string("Editable 字幕 fixture").size(), "Selected second dropped document");
		{
			std::ofstream out("drop-ui/second/shared.ass", std::ios::binary);
			out << second_bytes;
			Require(static_cast<bool>(out), "Could not write the dropped-path disambiguation witness");
		}
		auto const first = std::filesystem::absolute("drop-ui/first/shared.ass").lexically_normal();
		auto const second = std::filesystem::absolute("drop-ui/second/shared.ass").lexically_normal();
		auto const first_bytes = ReadBytes(first);
		recent.Add("Subtitle", "drop-old.ass");
		auto const requests = dialogs->open_requests;
		auto const interactions = dialogs->interactions.size();
		auto const initial_revision = ui_document.Revision();
		editor->OpenPaths({});
		Require(!loader.IsLoading() && !editor->CommandsBlocked() && ui_document.Revision() == initial_revision &&
					dialogs->interactions.size() == interactions && dialogs->open_requests == requests && !editor->GetInputChoiceDialog(),
				"Empty dropped paths changed the owner, invoked a picker or opened a chooser");
		for (auto const& input : std::array<std::vector<agi::fs::path>, 2>{{{agi::fs::path{}}, {"drop-ui/first/shared.ass", agi::fs::path{}}}}) {
			bool rejected = false;
			try {
				editor->OpenPaths(input);
			}
			catch (std::invalid_argument const&) {
				rejected = true;
			}
			Require(rejected && !loader.IsLoading() && !editor->CommandsBlocked() && !editor->GetInputChoiceDialog() &&
						ui_document.Revision() == initial_revision && dialogs->interactions.size() == interactions && dialogs->open_requests == requests &&
						*recent.Get("Subtitle") == std::vector<agi::fs::path>{"drop-old.ass"},
					"An empty dropped path became cwd or changed state before rejecting its invalid contract");
		}
		Pass("EditorDroppedPathsRejectEmptyElementBeforeIntake");
		editor->OpenPaths({"drop-ui/first/shared.ass"});
		Require(loader.IsLoading() && !editor->GetInputChoiceDialog(), "A single dropped path did not directly use ordinary OpenPath");
		PumpInteractiveCompletion();
		Require(ui_document.Path() == first && ui_document.CanSave() && !ui_document.IsModified() &&
					recent.GetEntry("Subtitle", 0) == first,
				"Single dropped path lost its owned absolute path, ordinary adoption or MRU policy");
		Pass("EditorDroppedPathsEmptyAndSingleUseSharedOpenPolicy");

		SetBody("Dropped paths retained dirty owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 9), TextPos(0, 2));
		editor->GetStartEditor()->SetText(L"invalid dropped timing");
		auto const owner_path = ui_document.Path();
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		auto const old_recent = *recent.Get("Subtitle");
		std::vector<std::pair<int, std::string>> owned_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			owned_rows.emplace_back(line.Id, line.GetEntryData());
		options.Flush();
		auto const initial_config = ReadBytes("drop-ui-options.json");
		auto retained = [&] {
			Require(ui_document.Path() == owner_path && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed &&
						ui_document.IsModified() && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.ActiveRow() == active &&
						ui_document.SelectedRows() == selected && editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid dropped timing" &&
						editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 9) && editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 2),
					"Unadopted dropped input changed the dirty owner, timing draft, native caret, selection or history");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> actual;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				actual.emplace_back(line.Id, line.GetEntryData());
			options.Flush();
			Require(actual == owned_rows && *recent.Get("Subtitle") == old_recent && ReadBytes(first) == first_bytes && ReadBytes(second) == second_bytes &&
						ReadBytes("drop-ui-options.json") == initial_config && dialogs->open_requests == requests,
					"Unadopted dropped input changed row identities, MRU, full configuration, source bytes or filename picker count");
		};
		auto begin = [&] {
			std::vector<agi::fs::path> input{"drop-ui/first/../first/shared.ass", "drop-ui/second/shared.ass", "drop-ui/first/shared.ass", "drop-ui/missing.unrecognized"};
			editor->OpenPaths(input);
			input.assign(2, "viewport.ass");
			auto *dialog = editor->GetInputChoiceDialog();
			Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening() && editor->CommandsBlocked() && !window->GetEnabled() &&
						!loader.IsLoading() && !editor->RequestClose() && !editor->QueryCommand("subtitle/open").enabled &&
						!editor->QueryCommand("subtitle/open/autosave").enabled,
					"Dropped paths did not retain their pre-reader chooser gate against competing commands and shutdown");
			auto *choices = dialog->GetChoices();
			Require(choices->GetItems().Count() == 4 && choices->GetSelectedItemIndex() == 0 && dialog->GetAcceptButton()->GetEnabled(),
					"Dropped paths filtered, deduplicated or lost their default selection");
			std::array<std::string, 4> const expected{"shared.ass — first", "shared.ass — second", "shared.ass — first", "missing.unrecognized"};
			for (vl::vint index = 0; index < choices->GetItems().Count(); ++index)
				Require(FromGac(choices->GetItems().Get(index)->GetText()) == expected[index],
						"Dropped-path chooser lost filename-first compact labels, input order or shortest parent disambiguation");
			return dialog;
		};
		auto verify_compact_labels = [&](std::vector<agi::fs::path> input, std::vector<std::string> const& expected) {
			editor->OpenPaths(input);
			input.assign(2, "viewport.ass");
			auto *choice = editor->GetInputChoiceDialog();
			Require(choice && choice->IsOpen() && !loader.IsLoading() && choice->GetChoices()->GetItems().Count() == static_cast<vl::vint>(expected.size()),
					"Compact dropped-path witnesses did not open the complete pre-reader choice list");
			for (vl::vint index = 0; index < choice->GetChoices()->GetItems().Count(); ++index)
				Require(FromGac(choice->GetChoices()->GetItems().Get(index)->GetText()) == expected[index],
						"Equal trailing parents did not use the shortest distinguishing suffix or preserve identical duplicate labels");
			Require(dialogs->interactions.size() == interactions, "Compact dropped-path witnesses prompted for dirty changes before acceptance");
			CompleteInputChoice(std::nullopt);
			retained();
		};
		auto const first_suffix = agi::fs::PathToString(agi::fs::path("first") / "common");
		auto const second_suffix = agi::fs::PathToString(agi::fs::path("second") / "common");
		verify_compact_labels({"drop-ui/first/common/shared.ass", "drop-ui/second/common/shared.ass", "drop-ui/first/common/shared.ass", "drop-ui/unique.ass"},
							  {"shared.ass — " + first_suffix, "shared.ass — " + second_suffix, "shared.ass — " + first_suffix, "unique.ass"});
		auto alternate_root = first.root_path().native();
		if (first.root_name().native().size() == 2 && first.root_name().native()[1] == L':') {
			alternate_root.front() = alternate_root.front() == L'Q' ? L'R' : L'Q';
			auto const same_parent = first.root_path() / "drop-label-root" / "common" / "shared.ass";
			auto const foreign_parent = agi::fs::path(alternate_root) / "drop-label-root" / "common" / "shared.ass";
			verify_compact_labels({same_parent, foreign_parent},
								  {"shared.ass — " + agi::fs::PathToString(same_parent.parent_path()), "shared.ass — " + agi::fs::PathToString(foreign_parent.parent_path())});
		}
		auto *dialog = begin();
		Require(dialogs->interactions.size() == interactions, "Dropped paths prompted for dirty changes before choosing a path");
		retained();
		Pass("EditorDroppedPathsOwnOrderedUnfilteredAbsoluteChoicesBeforeDirtyPrompt");
		dialog->GetChoices()->SetSelected(0, false);
		Require(!dialog->GetAcceptButton()->GetEnabled(), "Deselected dropped input left Accept enabled before deferred synchronization");
		aegisub::gacui::smoke::OwnedKeyIo(*dialog->GetWindow()).Run(L"!KeyPress:Enter");
		PumpRecoveryCallbacks();
		Require(dialog->IsOpen() && dialog->GetWindow()->GetOpening() && !loader.IsLoading() && dialogs->interactions.size() == interactions,
				"Return accepted an invalid dropped-path selection");
		CompleteInputChoice(std::nullopt);
		retained();
		for (int mode : {1, 2}) {
			begin();
			CompleteInputChoice(std::nullopt, mode);
			retained();
			Require(!editor->CommandsBlocked() && !loader.IsLoading() && dialogs->interactions.size() == interactions,
					"Dropped-path cancellation, Escape or window close reached dirty decision or retained the gate");
		}
		Pass("EditorDroppedPathsInvalidSelectionCancelEscapeAndCloseRetainDirtyOwner");

		begin();
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		CompleteInputChoice(1);
		retained();
		Require(!loader.IsLoading() && !editor->CommandsBlocked() && dialogs->interactions.size() == interactions + 1 && dialogs->decisions.empty(),
				"Chosen dropped path bypassed ordinary dirty Cancel");
		auto const errors_before = errors.size();
		begin();
		dialogs->decisions.push_back(agi::InteractionResult::No);
		CompleteInputChoice(3);
		Require(loader.IsLoading(), "Accepted unrecognized dropped path was filtered instead of reaching the shared reader");
		PumpInteractiveCompletion();
		retained();
		Require(errors.size() == errors_before + 1 && !errors.back().empty(), "Dropped reader failure did not report exactly once");
		begin();
		dialogs->decisions.push_back(agi::InteractionResult::No);
		CompleteInputChoice(1);
		WaitForCompletionPost();
		editor->CancelLoad();
		PumpInteractiveCompletion();
		retained();
		Require(errors.size() == errors_before + 1 && !editor->CommandsBlocked(), "Cancelled dropped worker reported an error or retained its owner gate");
		Pass("EditorDroppedPathsDirtyCancelFailureAndWorkerCancelRetainOwner");

		begin();
		Require(ui_document.ApplyText("Newer owner while dropped chooser is pending"), "Could not construct a newer dropped-input owner revision");
		auto const newer_revision = ui_document.Revision();
		auto const newer_interactions = dialogs->interactions.size();
		CompleteInputChoice(1);
		Require(!loader.IsLoading() && !editor->CommandsBlocked() && ui_document.Revision() == newer_revision &&
					ui_document.ActiveText() == "Newer owner while dropped chooser is pending" && *recent.Get("Subtitle") == old_recent &&
					dialogs->interactions.size() == newer_interactions && errors.size() == errors_before + 1,
				"Stale dropped selection reached dirty prompt, loaded a replacement or overwrote a newer owner");
		Pass("EditorDroppedPathsRejectStaleDocumentSelectionBeforeDirtyHandoff");
		begin();
		dialogs->decisions.push_back(agi::InteractionResult::No);
		CompleteInputChoice(1);
		Require(ui_document.Revision() == newer_revision && ui_document.Path() == owner_path && loader.IsLoading(),
				"Accepted dropped input published before the shared worker adoption boundary");
		PumpInteractiveCompletion();
		Require(ui_document.Path() == second && ui_document.ReadOnlyFile()->GetScriptInfo("Title") == "Selected second dropped document" &&
					ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !editor->HasDraft() &&
					recent.GetEntry("Subtitle", 0) == second && ReadBytes(first) == first_bytes && ReadBytes(second) == second_bytes,
				"Dropped chooser did not adopt only its exact selected path through ordinary history, backup and MRU policies");
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
	}

	void EditorDroppedPathsFormatChoicesUseSharedOwnedPolicies() {
		agi::Options options("drop-format-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		std::istringstream fixture_defaults{TxtOptionsDefaults};
		options.ConfigNext(fixture_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "drop-format-profile");
		agi::MRUManager recent("drop-format-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		agi::vfr::Framerate video(20.);
		auto restore = agi::make_scope_exit([&] { editor->SetTimecodesCallback({}); config::opt = previous_options; config::path = previous_paths; config::mru = previous_mru; });
		auto const original_path = ui_document.Path();
		WriteTxtFixture("drop-ui/text.txt");
		WriteMicroDvdFixture("drop-ui/timing.sub", false);
		auto const text = std::filesystem::absolute("drop-ui/text.txt").lexically_normal();
		auto const sub = std::filesystem::absolute("drop-ui/timing.sub").lexically_normal();
		auto const text_bytes = ReadBytes(text), sub_bytes = ReadBytes(sub);
		auto choose = [&](agi::fs::path const& path) {
			editor->OpenPaths({"drop-ui/first/shared.ass", path});
			Require(editor->GetInputChoiceDialog() && !loader.IsLoading(), "Format-specific dropped input bypassed its path selection stage");
			CompleteInputChoice(1);
		};
		SetBody("TXT dropped dirty owner Ω😀");
		editor->GetStartEditor()->SetText(L"invalid dropped TXT timing");
		auto const old_revision = ui_document.Revision();
		auto const old_recent = *recent.Get("Subtitle");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		choose(text);
		auto *txt = editor->GetTextImportOptionsDialog();
		Require(txt && txt->IsOpen() && !loader.IsLoading() && txt->GetActorSeparator()->GetText() == L":" &&
					txt->GetCommentStarter()->GetText() == L"#" && !txt->GetIncludeBlank()->GetSelected(),
				"Chosen dropped TXT did not enter ordinary pre-worker import options");
		txt->GetActorSeparator()->LoadTextAndClearUndoRedo(L"=");
		txt->GetIncludeBlank()->SetSelected(true);
		CompleteTxtOptions(false);
		Require(ui_document.Path() == original_path && ui_document.Revision() == old_revision && ui_document.IsModified() && ui_document.CanUndo() &&
					editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid dropped TXT timing" && *recent.Get("Subtitle") == old_recent &&
					OPT_GET("Tool/Import/Text/Actor Separator")->GetString() == ":" && !OPT_GET("Tool/Import/Text/Include Blank")->GetBool(),
				"Dropped TXT options Cancel changed its dirty owner, MRU or unaccepted shared defaults");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		choose(text);
		txt = editor->GetTextImportOptionsDialog();
		txt->GetActorSeparator()->LoadTextAndClearUndoRedo(L"=");
		txt->GetCommentStarter()->LoadTextAndClearUndoRedo(L"//");
		txt->GetIncludeBlank()->SetSelected(true);
		CompleteTxtOptions(true);
		Require(ui_document.Revision() == old_revision && loader.IsLoading() && OPT_GET("Tool/Import/Text/Actor Separator")->GetString() == "=" &&
					OPT_GET("Tool/Import/Text/Comment Starter")->GetString() == "//" && OPT_GET("Tool/Import/Text/Include Blank")->GetBool(),
				"Dropped TXT accepted settings failed to persist before its deferred worker publication");
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(1920);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(1080);
		PumpInteractiveCompletion();
		RequireTxtRows(*ui_document.ReadOnlyFile(), true);
		Require(ui_document.Path() == text && !ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !editor->HasDraft() &&
					ui_document.ReadOnlyFile()->GetScriptInfoAsInt("PlayResX") == 640 && ui_document.ReadOnlyFile()->GetScriptInfoAsInt("PlayResY") == 480 &&
					recent.GetEntry("Subtitle", 0) == text && ReadBytes(text) == text_bytes,
				"Dropped TXT did not adopt its owned resolution/options snapshot and ordinary conversion-only owner");
		Pass("EditorDroppedPathsTxtSelectionUsesOwnedOptionsAndSharedAdoption");

		SetBody("MicroDVD dropped dirty owner Ω😀");
		editor->GetStartEditor()->SetText(L"invalid dropped FPS timing");
		auto const fps_revision = ui_document.Revision();
		auto const fps_recent = *recent.Get("Subtitle");
		editor->SetTimecodesCallback([&] { return &video; });
		dialogs->decisions.push_back(agi::InteractionResult::No);
		choose(sub);
		PumpLoadChoiceOpen();
		Require(editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Get(0)->GetText() == L"From video (20)",
				"Dropped MicroDVD skipped the ordinary current-video FPS policy");
		CompleteLoadChoice(std::nullopt);
		PumpInteractiveCompletion();
		Require(ui_document.Path() == text && ui_document.Revision() == fps_revision && ui_document.IsModified() && ui_document.CanUndo() &&
					editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid dropped FPS timing" && *recent.Get("Subtitle") == fps_recent &&
					ReadBytes(sub) == sub_bytes,
				"Dropped FPS cancellation published an empty owner or lost its dirty draft, MRU or source bytes");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		choose(sub);
		PumpLoadChoiceOpen();
		video = agi::vfr::Framerate(30.);
		CompleteLoadChoice(0);
		Require(ui_document.Revision() == fps_revision && ui_document.Path() == text && loader.IsLoading(),
				"Dropped FPS accepted before its existing worker publication boundary");
		PumpInteractiveCompletion();
		RequireMicroDvdRows(*ui_document.ReadOnlyFile(), {1225, 2475, 3725}, {2475, 3725, 4975});
		Require(ui_document.Path() == sub && !ui_document.CanSave() && !ui_document.IsModified() && !ui_document.CanUndo() && !editor->HasDraft() &&
					recent.GetEntry("Subtitle", 0) == sub && ReadBytes(sub) == sub_bytes && ReadBytes(text) == text_bytes && dialogs->decisions.empty(),
				"Dropped FPS did not adopt its captured video snapshot, conversion-only owner and selected-path MRU");
		Pass("EditorDroppedPathsMicroDvdSelectionUsesOwnedFpsAndSharedAdoption");
		editor->SetTimecodesCallback({});
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
	}

	void EditorInputRequestCompletionAndSecondaryOwnership() {
		using aegisub::gacui::SubtitleInputDestination;
		using aegisub::gacui::SubtitleInputOutcome;
		agi::Options options("input-request-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		std::istringstream fixture_defaults{TxtOptionsDefaults};
		options.ConfigNext(fixture_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "input-request-profile");
		std::filesystem::create_directories(paths.Decode("?user"));
		agi::MRUManager recent("input-request-mru.json", "{}");
		recent.Add("Subtitle", "missing-secondary.ass");
		recent.Add("Subtitle", "input-request-old.ass");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore = agi::make_scope_exit([&] { editor->SetTimecodesCallback({}); config::opt = previous_options; config::path = previous_paths; config::mru = previous_mru; });
		auto const original_path = ui_document.Path();
		WriteFixture("secondary-input.ass");
		WriteTxtFixture("secondary-input.txt");
		WriteMicroDvdFixture("secondary-input.sub", false);
		auto const ass_bytes = ReadBytes("secondary-input.ass"), txt_bytes = ReadBytes("secondary-input.txt"), sub_bytes = ReadBytes("secondary-input.sub");
		SetBody("Primary retained during secondary intake Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 11), TextPos(0, 3));
		editor->GetStartEditor()->SetText(L"invalid primary input timing");
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const active = ui_document.ActiveRow();
		auto const selected = ui_document.SelectedRows();
		auto const old_recent = *recent.Get("Subtitle");
		auto const old_interactions = dialogs->interactions.size();
		std::vector<std::pair<int, std::string>> old_rows;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			old_rows.emplace_back(line.Id, line.GetEntryData());
		options.Flush();
		auto const initial_config = ReadBytes("input-request-options.json");
		auto retained = [&] {
			Require(ui_document.Path() == original_path && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed &&
						ui_document.IsModified() && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.ActiveRow() == active &&
						ui_document.SelectedRows() == selected && editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid primary input timing" &&
						editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 11) && editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 3),
					"Input request changed the primary revision, dirty owner, timing draft, caret, selection or history");
			RequireBookmark(ui_document, bookmark);
			std::vector<std::pair<int, std::string>> rows;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				rows.emplace_back(line.Id, line.GetEntryData());
			options.Flush();
			Require(rows == old_rows && *recent.Get("Subtitle") == old_recent && ReadBytes("secondary-input.ass") == ass_bytes &&
						ReadBytes("secondary-input.txt") == txt_bytes && ReadBytes("secondary-input.sub") == sub_bytes &&
						ReadBytes("input-request-options.json") == initial_config,
					"Input request changed primary row identities, MRU, source bytes or unaccepted configuration");
		};
		std::vector<std::pair<SubtitleInputOutcome, std::shared_ptr<SubtitleDocument>>> completions;
		auto completed = [&](SubtitleInputOutcome outcome, std::shared_ptr<SubtitleDocument> secondary) { completions.emplace_back(outcome, std::move(secondary)); };
		std::vector<std::optional<agi::fs::path>> selections;
		editor->SetExternalCommandsBlocked([] { return true; });
		Require(editor->CommandsBlocked() && !editor->HasBlockingInteraction(), "External resource reservation was mistaken for an editor-owned modal interaction");
		editor->SetExternalCommandsBlocked({});
		editor->ChooseInputPath({"secondary-input.ass", "secondary-input.txt"}, [&](auto selected_path) { selections.push_back(std::move(selected_path)); });
		CompleteInputChoice(0);
		Require(selections == std::vector<std::optional<agi::fs::path>>{std::filesystem::absolute("secondary-input.ass").lexically_normal()} &&
					!loader.IsLoading() && dialogs->interactions.size() == old_interactions,
				"ChooseInputPath did not return one owned selection without loading or dirty prompting");
		retained();
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		editor->OpenInputPath("secondary-input.ass", SubtitleInputDestination::Main, completed);
		Require(completions.size() == 1 && completions.back().first == SubtitleInputOutcome::Cancelled && !completions.back().second && !loader.IsLoading(),
				"Main dirty Cancel did not settle its input request exactly once without a secondary owner");
		retained();
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenInputPath("secondary-input.txt", SubtitleInputDestination::Main, completed);
		Require(editor->GetTextImportOptionsDialog()->IsOpen() && completions.size() == 1 && !loader.IsLoading(),
				"Main input request settled before its owned TXT options decision");
		editor->GetTextImportOptionsDialog()->GetActorSeparator()->LoadTextAndClearUndoRedo(L"=");
		CompleteTxtOptions(false);
		PumpRecoveryCallbacks();
		Require(completions.size() == 2 && completions.back().first == SubtitleInputOutcome::Cancelled && !completions.back().second,
				"Main TXT Cancel did not settle its request exactly once");
		retained();
		Pass("EditorInputRequestsSettleDirtyAndTxtCancellationExactlyOnce");

		auto const settled_interactions = dialogs->interactions.size();
		editor->OpenInputPath("secondary-input.ass", SubtitleInputDestination::Secondary, completed);
		Require(loader.IsLoading() && completions.size() == 2 && dialogs->interactions.size() == settled_interactions,
				"Secondary input prompted for primary dirty changes or published before its reader");
		WaitForCompletionPost();
		retained();
		PumpInteractiveCompletion();
		Require(completions.size() == 3 && completions.back().first == SubtitleInputOutcome::Completed && completions.back().second,
				"Secondary ASS did not return one owned result");
		auto secondary = completions.back().second;
		auto const *file = secondary->ReadOnlyFile();
		Require(OPT_GET("App/Auto/Backup")->GetBool(), "Secondary backup suppression witness requires the ordinary backup policy to remain enabled");
		Require(secondary->Path() == "secondary-input.ass" && secondary->RowCount() == 2 && !secondary->IsModified() && !secondary->CanUndo() &&
					file->GetScriptInfo("Title") == "Editable 字幕 fixture" && file->GetScriptInfo("UnknownField") == "retained value" &&
					file->Styles.size() == 1 && file->Styles.front().font == "Arial" && file->Styles.front().fontsize == 27 &&
					file->Extradata.size() == 1 && file->Extradata.front().key == "editor.key" && file->Extradata.front().value == "payload" &&
					file->Events.front().Text.get() == LongText("Original") && file->Events.front().Start.GetMillisecond() == 1230 &&
					file->Events.front().End.GetMillisecond() == 4560 && file->Events.front().Actor.get() == "語り手" &&
					file->Events.front().ExtradataIds.get() == std::vector<std::uint32_t>{0} && file->Events.back().Comment &&
					file->Events.back().Text.get() == "Unchanged comment",
				"Secondary ASS lost full document metadata, style, extradata, event order, timing or literal content");
		Require(!std::filesystem::exists(paths.Decode("?user/autoback/secondary-input.ORIGINAL.ass")), "Secondary intake created a main-document original backup");
		retained();
		Pass("EditorSecondaryInputOwnsFullContentWithoutPrimaryAdoptionBackupOrMru");

		agi::vfr::Framerate video(20.);
		editor->SetTimecodesCallback([&] { return &video; });
		editor->OpenInputPath("secondary-input.sub", SubtitleInputDestination::Secondary, completed);
		PumpLoadChoiceOpen();
		Require(completions.size() == 3 && editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Get(0)->GetText() == L"From video (20)",
				"Secondary MicroDVD did not reuse the shared owned FPS choice stage");
		video = agi::vfr::Framerate(30.);
		CompleteLoadChoice(0);
		PumpInteractiveCompletion();
		Require(completions.size() == 4 && completions.back().first == SubtitleInputOutcome::Completed && completions.back().second &&
					dialogs->interactions.size() == settled_interactions,
				"Secondary FPS acceptance did not return one owned result without primary dirty prompting");
		RequireMicroDvdRows(*completions.back().second->ReadOnlyFile(), {1225, 2475, 3725}, {2475, 3725, 4975});
		Require(secondary->ReadOnlyFile()->Events.front().Text.get() == LongText("Original"), "Reusing secondary intake mutated an earlier returned document");
		retained();
		editor->OpenInputPath("secondary-input.sub", SubtitleInputDestination::Secondary, completed);
		PumpLoadChoiceOpen();
		CompleteLoadChoice(std::nullopt);
		PumpInteractiveCompletion();
		Require(completions.size() == 5 && completions.back().first == SubtitleInputOutcome::Cancelled && !completions.back().second,
				"Secondary FPS cancellation did not settle exactly once without an empty result owner");
		retained();
		Pass("EditorSecondaryInputReusesOwnedFpsChoicesAndCancellation");

		auto const error_count = errors.size();
		editor->OpenInputPath("missing-secondary.ass", SubtitleInputDestination::Secondary, completed);
		PumpInteractiveCompletion();
		Require(completions.size() == 6 && completions.back().first == SubtitleInputOutcome::Failed && !completions.back().second && errors.size() == error_count + 1,
				"Secondary reader failure did not report and settle exactly once");
		retained();
		editor->OpenInputPath("secondary-input.ass", SubtitleInputDestination::Secondary, completed);
		WaitForCompletionPost();
		editor->CancelLoad();
		PumpInteractiveCompletion();
		Require(completions.size() == 7 && completions.back().first == SubtitleInputOutcome::Cancelled && !completions.back().second && errors.size() == error_count + 1,
				"Secondary worker cancellation failed to settle once without a publication or extra error");
		retained();
		editor->OpenInputPath("secondary-input.ass", SubtitleInputDestination::Secondary, completed);
		WaitForCompletionPost();
		Require(ui_document.ApplyText("New primary revision before secondary publication"), "Could not create a stale secondary input request");
		auto const newer_revision = ui_document.Revision();
		PumpInteractiveCompletion();
		Require(completions.size() == 8 && completions.back().first == SubtitleInputOutcome::Stale && !completions.back().second &&
					ui_document.Revision() == newer_revision && *recent.Get("Subtitle") == old_recent && errors.size() == error_count + 1,
				"Stale secondary completion published into a newer owner, failed to settle, or reported a normal invalidation as an error");
		{
			SubtitleDocument detached_document;
			aegisub::gacui::SubtitleLoader detached_loader;
			auto detached_window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
			auto detached_editor = std::make_unique<aegisub::gacui::EditorWindow>(*detached_window, detached_document, detached_loader, dialogs, dialogs, [this](auto const& error) { ReportError(error); });
			int late_callbacks = 0;
			detached_editor->OpenInputPath("secondary-input.ass", SubtitleInputDestination::Secondary, [&](auto, auto const&) { ++late_callbacks; });
			Require(detached_loader.IsLoading(), "Detached-host witness did not start its secondary reader");
			detached_loader.CancelAndWait();
			detached_editor.reset();
			detached_window.reset();
			PumpRecoveryCallbacks();
			Require(late_callbacks == 0 && !detached_document.HasDocument() && errors.size() == error_count + 1,
					"Destroyed editor delivered a late secondary callback or adopted into its borrowed document");
		}
		Pass("EditorInputRequestsSettleFailureCancelAndStaleAndSuppressDestroyedHost");
		editor->SetTimecodesCallback({});
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
	}

	void EditorAutosaveCommandOpensOwnedRecoveryWithoutFilenamePicker() {
		agi::Options options("recovery-command-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "recovery-command-profile");
		for (auto const& directory : {"?user/autosave", "?user/autoback", "?user/recovered"})
			std::filesystem::create_directories(paths.Decode(directory));
		WriteFixture(paths.Decode("?user/autosave/Recovery.2026-10-21-12-34-56.AUTOSAVE.ass"));
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		auto const path = ui_document.Path();
		auto const revision = ui_document.Revision();
		auto const requests = dialogs->open_requests;
		std::vector<GuiWindow *> existing;
		for (auto *candidate : GetApplication()->GetWindows())
			existing.push_back(candidate);
		auto const command = editor->QueryCommand("subtitle/open/autosave");
		Require(command.exists && command.enabled, "The subtitle/open/autosave recovery command is not registered and enabled");
		Require(editor->ExecuteCommand("subtitle/open/autosave"), "The recovery command was not handled");
		GuiWindow *recovery = nullptr;
		for (auto *candidate : GetApplication()->GetWindows()) {
			if (candidate->GetOpening() && std::ranges::find(existing, candidate) == existing.end()) {
				Require(!recovery, "The recovery command opened more than one consumer window");
				recovery = candidate;
			}
		}
		Require(recovery && editor->CommandsBlocked() && !window->GetEnabled() && !loader.IsLoading() && dialogs->open_requests == requests &&
					ui_document.Path() == path && ui_document.Revision() == revision,
				"Recovery did not open an owned modal consumer without invoking the filename picker or replacing the document");
		auto handle = windows::GetWindowsForm(recovery->GetNativeWindow())->GetWindowHandle();
		recovery->Close();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		std::deque<agi::dispatch::Thunk> callbacks;
		{
			std::scoped_lock lock(pending_mutex);
			callbacks.swap(pending);
		}
		for (auto& callback : callbacks)
			callback();
		Require(window->GetEnabled() && !editor->CommandsBlocked() && !loader.IsLoading() && dialogs->open_requests == requests &&
					ui_document.Path() == path && ui_document.Revision() == revision,
				"Closing recovery did not release its owned command gate without loading or changing the document");
		Pass("EditorAutosaveCommandOpensOwnedRecoveryWithoutFilenamePicker");
	}

	void PumpRecoveryCallbacks() {
		std::deque<agi::dispatch::Thunk> callbacks;
		{
			std::scoped_lock lock(pending_mutex);
			callbacks.swap(pending);
		}
		for (auto& callback : callbacks)
			callback();
	}

	void SelectRecoveryFile(std::string_view name) {
		auto *dialog = editor->GetAutosaveRecoveryDialog();
		Require(dialog && dialog->IsOpen(), "Recovery file selection requires its owned dialog");
		PumpRecoveryCallbacks();
		auto *files = dialog->GetFiles();
		for (vl::vint index = 0; index < files->GetItems().Count(); ++index) {
			if (FromGac(files->GetItems().Get(index)->GetText()) == name) {
				files->SetSelected(index, true);
				PumpRecoveryCallbacks();
				Require(dialog->GetVersions()->GetSelectedItemIndex() == 0 && dialog->GetOpenButton()->GetEnabled(),
						"Recovery file selection did not default to its newest valid version");
				return;
			}
		}
		throw std::runtime_error("Recovery did not list a required logical filename: " + std::string(name));
	}

	void CompleteRecovery(bool accept, bool close = false, bool double_click = false) {
		auto *dialog = editor->GetAutosaveRecoveryDialog();
		Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening(), "Recovery completion requires a live owned window");
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		if (close)
			dialog->GetWindow()->Close();
		else if (double_click) {
			auto *versions = dialog->GetVersions();
			GuiItemMouseEventArgs event(versions->GetBoundsComposition());
			event.itemIndex = versions->GetSelectedItemIndex();
			event.left = true;
			versions->ItemLeftButtonDoubleClick.Execute(event);
		}
		else {
			auto *button = accept ? dialog->GetOpenButton() : dialog->GetCancelButton();
			Require(button->GetEnabled(), "The requested recovery completion button is disabled");
			GuiEventArgs event(button->GetBoundsComposition());
			button->Clicked.Execute(event);
		}
		Require(editor->CommandsBlocked() && !loader.IsLoading() && !editor->RequestClose(), "Recovery released its gate or allowed shutdown before native modal completion");
		editor->OpenPath("viewport.ass");
		Require(!loader.IsLoading(), "A competing path intake bypassed recovery's pending close");
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		PumpRecoveryCallbacks();
		Require(!editor->GetAutosaveRecoveryDialog() || !editor->GetAutosaveRecoveryDialog()->IsOpen(), "Recovery retained its completed modal transaction");
	}

	void EditorRecoveryCatalogSelectionAndGuardedFormatHandoffs() {
		agi::Options options("recovery-ui-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		std::istringstream platform_defaults{std::string(reinterpret_cast<char const *>(default_config_platform), default_config_platform_size)};
		options.ConfigNext(platform_defaults);
		std::istringstream fixture_defaults{TxtOptionsDefaults};
		options.ConfigNext(fixture_defaults);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "recovery-ui-profile");
		for (auto const& directory : {"?user/autosave", "?user/autoback", "?user/recovered", "?user/next-autosave", "?user/empty"})
			std::filesystem::create_directories(paths.Decode(directory));
		agi::MRUManager recent("recovery-ui-mru.json", "{}");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore = agi::make_scope_exit([&] { editor->SetTimecodesCallback({}); config::opt = previous_options; config::path = previous_paths; config::mru = previous_mru; });
		auto const original_path = ui_document.Path();
		auto const latest = paths.Decode("?user/autosave/Story.2026-10-21-12-34-56.AUTOSAVE.ass");
		auto const older = paths.Decode("?user/autosave/Story.2026-10-20-12-34-56.AUTOSAVE.ass");
		auto const plain = paths.Decode("?user/autoback/Plain.ORIGINAL.ass");
		auto const crash = paths.Decode("?user/recovered/Crash.ass");
		auto const text = paths.Decode("?user/autoback/Text.ORIGINAL.txt");
		auto const sub = paths.Decode("?user/autoback/Sub.ORIGINAL.sub");
		auto const xml = paths.Decode("?user/autoback/Xml.ORIGINAL.ttxt");
		auto const srt = paths.Decode("?user/autoback/Srt.ORIGINAL.srt");
		auto const broken = paths.Decode("?user/autoback/Broken.ORIGINAL.ass");
		auto write_ass = [&](agi::fs::path const& path, std::string const& title) {
			WriteFixture(path);
			auto bytes = ReadBytes(path);
			bytes.replace(bytes.find("Editable 字幕 fixture"), std::string("Editable 字幕 fixture").size(), title);
			std::ofstream output(path, std::ios::binary);
			output << bytes;
			Require(static_cast<bool>(output), "Could not write a recovery version witness");
		};
		write_ass(latest, "Latest recovery version");
		write_ass(older, "Older selected recovery version");
		write_ass(plain, "Original backup version");
		write_ass(crash, "Recovered crash version");
		WriteTxtFixture(text);
		WriteMicroDvdFixture(sub, false);
		WriteTtxtFixture(xml, true);
		{
			std::ofstream output(srt, std::ios::binary);
			output << "1\n00:00:01,250 --> 00:00:03,750\nRecovered SRT Ω😀\n\n";
			Require(static_cast<bool>(output), "Could not write the recovery SRT witness");
		}
		{
			std::ofstream output(broken, std::ios::binary);
			output << "[Script Info]\nScriptType: v4.00+\n[Events]\nDialogue: malformed\n";
			Require(static_cast<bool>(output), "Could not write the malformed recovery witness");
		}
		std::vector<std::pair<agi::fs::path, std::string>> sources;
		auto const timestamp_origin = std::filesystem::file_time_type::clock::now() -
									  std::chrono::duration_cast<std::filesystem::file_time_type::duration>(std::chrono::system_clock::now().time_since_epoch());
		for (auto const& path : {latest, older, plain, crash, text, sub, xml, srt, broken}) {
			std::filesystem::last_write_time(path, timestamp_origin + std::chrono::seconds(1000000000));
			sources.emplace_back(path, ReadBytes(path));
		}
		recent.Add("Subtitle", "recovery-old.ass");
		auto const old_recent = *recent.Get("Subtitle");
		SetBody("Recovery retained owner Ω😀");
		editor->GetTextEditor()->SetCaret(TextPos(0, 8), TextPos(0, 2));
		editor->GetStartEditor()->SetText(L"invalid recovery timing");
		auto const revision = ui_document.Revision();
		auto const bookmark = ui_document.TextSelection();
		auto const active = ui_document.ActiveRow();
		auto const selection = ui_document.SelectedRows();
		auto const requests = dialogs->open_requests;
		auto const interactions = dialogs->interactions.size();
		auto const initial_errors = errors.size();
		options.Flush();
		auto const initial_config = ReadBytes("recovery-ui-options.json");
		auto retained = [&] {
			Require(ui_document.Path() == original_path && ui_document.Revision() == revision && ui_document.IsModified() && ui_document.CanUndo() &&
						!ui_document.CanRedo() && ui_document.ActiveText() == "Recovery retained owner Ω😀" && ui_document.ActiveRow() == active &&
						ui_document.SelectedRows() == selection && editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid recovery timing" &&
						editor->GetTextEditor()->GetCaretBegin() == TextPos(0, 8) && editor->GetTextEditor()->GetCaretEnd() == TextPos(0, 2) &&
						*recent.Get("Subtitle") == old_recent && dialogs->open_requests == requests,
					"Unadopted recovery changed the document, dirty draft, exact native caret, selection, history, MRU or filename picker count");
			RequireBookmark(ui_document, bookmark);
			for (auto const& [path, bytes] : sources)
				Require(ReadBytes(path) == bytes, "Recovery changed an original candidate's bytes");
		};
		auto begin = [&] {
			Require(editor->ExecuteCommand("subtitle/open/autosave"), "The registered recovery command was not handled");
			auto *dialog = editor->GetAutosaveRecoveryDialog();
			Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening() && editor->CommandsBlocked() && !loader.IsLoading() &&
						!window->GetEnabled() && !editor->QueryCommand("subtitle/open/autosave").enabled && dialogs->open_requests == requests && !editor->RequestClose(),
					"Recovery did not retain an owned modal gate before any reader or native filename picker");
			PumpRecoveryCallbacks();
			return dialog;
		};
		auto *dialog = begin();
		Require(dialog->GetFiles()->GetItems().Count() == 8 && dialog->GetFiles()->GetSelectedItemIndex() == 0 &&
					FromGac(dialog->GetFiles()->GetItems().Get(0)->GetText()) == "Story" && dialog->GetVersions()->GetItems().Count() == 2 &&
					dialog->GetVersions()->GetSelectedItemIndex() == 0 && dialog->GetOpenButton()->GetEnabled(),
				"Recovery did not group all eligible source kinds or select the newest file/version by default");
		dialog->GetFiles()->SetSelected(0, false);
		Require(!dialog->GetOpenButton()->GetEnabled(), "Deselecting a recovery file left Open enabled before deferred list synchronization");
		aegisub::gacui::smoke::OwnedKeyIo(*dialog->GetWindow()).Run(L"!KeyPress:Enter");
		PumpRecoveryCallbacks();
		Require(dialog->IsOpen() && dialog->GetWindow()->GetOpening() && dialog->GetVersions()->GetItems().Count() == 0 &&
					!dialog->GetOpenButton()->GetEnabled() && !loader.IsLoading() && dialogs->interactions.size() == interactions,
				"Return accepted a recovery after its file selection was cleared");
		SelectRecoveryFile("Story");
		Pass("EditorRecoveryFileDeselectDisablesOpenImmediatelyAndReturnCannotAccept");
		dialog->GetVersions()->SetSelected(0, false);
		Require(!dialog->GetOpenButton()->GetEnabled(), "Deselecting a recovery version left Open enabled");
		dialog->GetVersions()->SetSelected(1, true);
		PumpRecoveryCallbacks();
		Require(dialog->GetOpenButton()->GetEnabled(), "Selecting an older valid recovery version did not enable Open");
		CompleteRecovery(false);
		retained();
		Require(dialogs->interactions.size() == interactions && errors.size() == initial_errors, "Recovery Cancel prompted for dirty changes or reported an error");
		options.Flush();
		Require(ReadBytes("recovery-ui-options.json") == initial_config, "Recovery Cancel persisted a configuration change");
		begin();
		CompleteRecovery(false, true);
		retained();
		Require(dialogs->interactions.size() == interactions, "Closing recovery prompted for dirty changes");
		Pass("EditorRecoveryCancelAndClosePreserveDirtyOwnerBeforeDirtyPrompt");

		dialog = begin();
		OPT_SET("Path/Auto/Save")->SetString("?user/next-autosave");
		write_ass(paths.Decode("?user/next-autosave/Next.2026-10-22-00-00-00.AUTOSAVE.ass"), "Next configured catalog");
		Require(dialog->GetFiles()->GetItems().Count() == 8 && FromGac(dialog->GetFiles()->GetItems().Get(0)->GetText()) == "Story",
				"An open recovery catalog changed after global directory configuration changed");
		CompleteRecovery(false);
		dialog = begin();
		Require(dialog->GetFiles()->GetItems().Count() == 8 && FromGac(dialog->GetFiles()->GetItems().Get(0)->GetText()) == "Next" &&
					dialog->GetVersions()->GetItems().Count() == 1,
				"Reopened recovery ignored the newly configured directory or reused its previous versions");
		CompleteRecovery(false);
		retained();
		OPT_SET("Path/Auto/Save")->SetString("?user/autosave");
		Pass("EditorRecoveryCatalogOwnsConfigurationUntilNextReopen");

		begin();
		SelectRecoveryFile("Story");
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		CompleteRecovery(true);
		retained();
		Require(!loader.IsLoading() && dialogs->decisions.empty() && dialogs->interactions.size() == interactions + 1 && !editor->CommandsBlocked(),
				"Recovery selection bypassed dirty Cancel or failed to release the picker gate");
		begin();
		SelectRecoveryFile("Broken");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		CompleteRecovery(true);
		Require(loader.IsLoading(), "Accepted malformed recovery did not use the existing asynchronous reader");
		PumpInteractiveCompletion();
		retained();
		Require(errors.size() == initial_errors + 1 && dialogs->decisions.empty(), "Failed recovery did not report exactly one reader error");
		begin();
		SelectRecoveryFile("Story");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		CompleteRecovery(true);
		WaitForCompletionPost();
		editor->CancelLoad();
		PumpInteractiveCompletion();
		retained();
		Require(errors.size() == initial_errors + 1, "Cancelled recovery worker reported an error");
		Pass("EditorRecoveryDirtyCancelReaderFailureAndWorkerCancelRetainOwner");

		begin();
		SelectRecoveryFile("Story");
		editor->GetAutosaveRecoveryDialog()->GetVersions()->SetSelected(1, true);
		PumpRecoveryCallbacks();
		dialogs->decisions.push_back(agi::InteractionResult::No);
		CompleteRecovery(true, false, true);
		retained();
		PumpInteractiveCompletion();
		Require(ui_document.Path() == older && ui_document.ReadOnlyFile()->GetScriptInfo("Title") == "Older selected recovery version" &&
					!ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !editor->HasDraft() && ui_document.CanSave() &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>({older, "recovery-old.ass"}) &&
					ReadBytes(paths.Decode("?user/autoback/Story.2026-10-20-12-34-56.AUTOSAVE.ORIGINAL.ass")) == ReadBytes(older),
				"Recovery did not adopt the selected older version through the shared backup/MRU/history boundary");
		Pass("EditorRecoveryOlderVersionAdoptsOnlyAfterWorkerPublicationWithBackupAndMru");

		for (auto const& [name, path, title] : std::array<std::tuple<char const *, agi::fs::path, char const *>, 2>{{{"Plain", plain, "Original backup version"}, {"Crash", crash, "Recovered crash version"}}}) {
			begin();
			SelectRecoveryFile(name);
			CompleteRecovery(true);
			PumpInteractiveCompletion();
			Require(ui_document.Path() == path && ui_document.ReadOnlyFile()->GetScriptInfo("Title") == title && ui_document.CanSave() &&
						!ui_document.IsModified() && !ui_document.CanUndo() && recent.GetEntry("Subtitle", 0) == path,
					"Original/recovered ASS intake did not use the normal clean document adoption path");
		}
		Pass("EditorRecoveryOriginalAndRecoveredAssUseSharedAdoption");

		begin();
		SelectRecoveryFile("Text");
		CompleteRecovery(true);
		Require(!loader.IsLoading() && editor->GetTextImportOptionsDialog() && editor->GetTextImportOptionsDialog()->IsOpen(),
				"Recovered TXT bypassed its owned ordinary import-options stage");
		auto const before_txt = ui_document.Path();
		CompleteTxtOptions(false);
		Require(ui_document.Path() == before_txt && !loader.IsLoading() && !editor->CommandsBlocked(), "Cancelled recovered TXT options replaced the current owner");
		begin();
		SelectRecoveryFile("Text");
		CompleteRecovery(true);
		auto *txt = editor->GetTextImportOptionsDialog();
		txt->GetActorSeparator()->LoadTextAndClearUndoRedo(L"=");
		txt->GetCommentStarter()->LoadTextAndClearUndoRedo(L"//");
		txt->GetIncludeBlank()->SetSelected(true);
		CompleteTxtOptions(true);
		PumpInteractiveCompletion();
		RequireTxtRows(*ui_document.ReadOnlyFile(), true);
		Require(ui_document.Path() == text && !ui_document.CanSave() && !ui_document.IsModified() && !editor->HasDraft() && recent.GetEntry("Subtitle", 0) == text,
				"Accepted recovered TXT did not adopt its conversion-only owner through ordinary import policy");
		Pass("EditorRecoveryTxtOriginalUsesOwnedOptionsCancelAndAcceptedConversionPolicy");

		agi::vfr::Framerate video(20.);
		editor->SetTimecodesCallback([&] { return &video; });
		begin();
		SelectRecoveryFile("Sub");
		CompleteRecovery(true);
		PumpLoadChoiceOpen();
		Require(editor->GetLoadChoiceDialog()->GetChoices()->GetItems().Get(0)->GetText() == L"From video (20)", "Recovered MicroDVD did not use ordinary video-FPS choices");
		CompleteLoadChoice(std::nullopt);
		PumpInteractiveCompletion();
		Require(ui_document.Path() == text && !ui_document.CanSave() && !loader.IsLoading(), "Cancelled recovered FPS replaced the TXT owner");
		begin();
		SelectRecoveryFile("Sub");
		CompleteRecovery(true);
		PumpLoadChoiceOpen();
		CompleteLoadChoice(0);
		PumpInteractiveCompletion();
		RequireMicroDvdRows(*ui_document.ReadOnlyFile(), {1225, 2475, 3725}, {2475, 3725, 4975});
		Require(ui_document.Path() == sub && !ui_document.CanSave() && !ui_document.IsModified() && recent.GetEntry("Subtitle", 0) == sub,
				"Recovered MicroDVD did not publish its selected ordinary-FPS conversion-only owner");
		Pass("EditorRecoveryMicroDvdOriginalUsesOwnedFpsCancelAndAcceptedConversionPolicy");
		editor->SetTimecodesCallback({});

		begin();
		SelectRecoveryFile("Xml");
		CompleteRecovery(true);
		PumpInteractiveCompletion();
		RequireTtxtRows(*ui_document.ReadOnlyFile());
		Require(ui_document.Path() == xml && !ui_document.CanSave() && !ui_document.IsModified() && recent.GetEntry("Subtitle", 0) == xml,
				"Recovered TTXT original lost its ordinary conversion-only owner policy");
		begin();
		SelectRecoveryFile("Srt");
		CompleteRecovery(true);
		PumpInteractiveCompletion();
		Require(ui_document.Path() == srt && ui_document.CanSave() && !ui_document.IsModified() && ui_document.RowCount() == 1 &&
					ui_document.ActiveText() == "Recovered SRT Ω😀" && ui_document.ActiveLine()->Start == 1250 && ui_document.ActiveLine()->End == 3750 &&
					recent.GetEntry("Subtitle", 0) == srt,
				"Recovered SRT original lost exact Unicode/timing or its writable owner policy");
		for (auto const& [path, bytes] : sources)
			Require(ReadBytes(path) == bytes, "Recovery format intake changed an original candidate's bytes");
		Require(dialogs->open_requests == requests && dialogs->decisions.empty() && errors.size() == initial_errors + 1,
				"Recovery format sequence used a filename picker, leaked dirty decisions or reported unexpected errors");
		Pass("EditorRecoveryTtxtAndSrtOriginalsRetainOrdinaryFormatPoliciesAndSourceBytes");

		auto const removed = paths.Decode("?user/autosave/Removed.2026-10-19-00-00-00.AUTOSAVE.ass");
		write_ass(removed, "Selected but removed before loading");
		auto const removal_revision = ui_document.Revision();
		auto const removal_recent = *recent.Get("Subtitle");
		begin();
		SelectRecoveryFile("Removed");
		Require(std::filesystem::remove(removed), "Could not remove the selected recovery race witness");
		CompleteRecovery(true);
		Require(loader.IsLoading(), "A removed recovery selection bypassed the existing reader error boundary");
		PumpInteractiveCompletion();
		Require(ui_document.Path() == srt && ui_document.Revision() == removal_revision && ui_document.ActiveText() == "Recovered SRT Ω😀" &&
					!ui_document.IsModified() && !ui_document.CanUndo() && *recent.Get("Subtitle") == removal_recent &&
					errors.size() == initial_errors + 2 && dialogs->open_requests == requests && !editor->CommandsBlocked(),
				"A recovery removed after selection changed its retained owner/MRU or failed to report exactly one error");
		Pass("EditorRecoveryRemovedSelectionReportsOneErrorWithoutChangingOwner");

		begin();
		SelectRecoveryFile("Story");
		auto const stale_revision = ui_document.Revision();
		Require(ui_document.ApplyText("Newer owner while recovery is open"), "Could not prepare a stale recovery selection");
		CompleteRecovery(true);
		Require(!loader.IsLoading() && ui_document.Path() == srt && ui_document.Revision() == stale_revision + 1 &&
					ui_document.ActiveText() == "Newer owner while recovery is open" && dialogs->decisions.empty(),
				"A stale recovery selection was handed to intake after the document revision changed");
		Pass("EditorRecoveryRejectsStaleDocumentSelectionBeforeDirtyHandoff");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
		OPT_SET("Path/Auto/Save")->SetString("?user/empty");
		OPT_SET("Path/Auto/Backup")->SetString("?user/empty");
		agi::Path empty_paths;
		empty_paths.SetToken("?user", std::filesystem::current_path() / "recovery-empty-profile");
		config::path = &empty_paths;
		dialog = begin();
		Require(dialog->GetFiles()->GetItems().Count() == 0 && dialog->GetVersions()->GetItems().Count() == 0 &&
					dialog->GetFiles()->GetSelectedItemIndex() == -1 && dialog->GetVersions()->GetSelectedItemIndex() == -1 && !dialog->GetOpenButton()->GetEnabled(),
				"An empty recovery catalog synthesized a selection or enabled Open");
		CompleteRecovery(false);
		Require(!editor->CommandsBlocked() && ui_document.Path() == original_path && !loader.IsLoading(), "Empty recovery Cancel did not release its owner");
		Pass("EditorRecoveryEmptyCatalogDisablesOpenAndCancelsWithoutLoading");

		config::path = &paths;
		OPT_SET("Path/Auto/Backup")->SetString("?user/autoback");
		auto const source_directory = paths.Decode("?user/source-owner");
		auto const foreign_script = paths.Decode("?user/foreign-script");
		for (auto const& directory : {source_directory, source_directory / "saved-autosave", source_directory / "saved-backup", foreign_script / "saved-autosave", foreign_script / "saved-backup"})
			std::filesystem::create_directories(directory);
		auto const source_owner = source_directory / "owner.ass";
		write_ass(source_owner, "Source directory recovery owner");
		write_ass(source_directory / "SiblingAuto.2026-10-21-00-00-00.AUTOSAVE.ass", "Source sibling autosave");
		write_ass(source_directory / "SiblingBackup.ORIGINAL.ass", "Source sibling original");
		write_ass(source_directory / "saved-autosave/NestedAuto.2026-10-21-00-00-00.AUTOSAVE.ass", "Script-relative autosave");
		write_ass(source_directory / "saved-backup/NestedBackup.ORIGINAL.ass", "Script-relative original");
		write_ass(foreign_script / "WrongSibling.2026-10-21-00-00-00.AUTOSAVE.ass", "Wrong global script sibling");
		write_ass(foreign_script / "saved-autosave/WrongAuto.2026-10-21-00-00-00.AUTOSAVE.ass", "Wrong global script autosave");
		write_ass(foreign_script / "saved-backup/WrongBackup.ORIGINAL.ass", "Wrong global script original");
		editor->OpenPath(source_owner);
		PumpInteractiveCompletion();
		agi::Path scoped_paths = empty_paths;
		scoped_paths.SetToken("?script", foreign_script);
		config::path = &scoped_paths;
		auto const global_script = scoped_paths.Decode("?script");
		auto const source_revision = ui_document.Revision();
		auto const source_recent = *recent.Get("Subtitle");
		auto const source_bytes = ReadBytes(source_owner);
		auto const source_errors = errors.size();
		auto verify_source_cancel = [&] {
			Require(ui_document.Path() == source_owner && ui_document.Revision() == source_revision && !ui_document.IsModified() && !ui_document.CanUndo() &&
						!editor->HasDraft() && !editor->CommandsBlocked() && !loader.IsLoading() && *recent.Get("Subtitle") == source_recent &&
						ReadBytes(source_owner) == source_bytes && errors.size() == source_errors && scoped_paths.Decode("?script") == global_script,
					"Source-relative recovery Cancel changed its owner, MRU, source bytes or global script token");
		};
		auto verify_catalog = [&](std::vector<std::string> expected) {
			dialog = begin();
			std::vector<std::string> actual;
			actual.reserve(static_cast<std::size_t>(dialog->GetFiles()->GetItems().Count()));
			for (vl::vint index = 0; index < dialog->GetFiles()->GetItems().Count(); ++index)
				actual.push_back(FromGac(dialog->GetFiles()->GetItems().Get(index)->GetText()));
			std::ranges::sort(actual);
			std::ranges::sort(expected);
			Require(actual == expected && scoped_paths.Decode("?script") == global_script,
					"Recovery resolved its source directories through the global script token or mutated that token");
			for (auto const& name : expected) {
				SelectRecoveryFile(name);
				Require(dialog->GetVersions()->GetItems().Count() == 1, "Source-relative recovery grouped an unrelated directory's version");
			}
			CompleteRecovery(false);
			verify_source_cancel();
		};
		OPT_SET("Path/Auto/Save")->SetString("");
		OPT_SET("Path/Auto/Backup")->SetString("");
		verify_catalog({"SiblingAuto", "SiblingBackup"});
		Require(OPT_GET("Path/Auto/Save")->GetString().empty() && OPT_GET("Path/Auto/Backup")->GetString().empty(),
				"Empty recovery directory fallback persisted a resolved path into shared configuration");
		Pass("EditorRecoveryEmptyConfiguredDirectoriesUseSourceParentWithoutGlobalScriptMutation");
		OPT_SET("Path/Auto/Save")->SetString("?script/saved-autosave");
		OPT_SET("Path/Auto/Backup")->SetString("?script/saved-backup");
		verify_catalog({"NestedAuto", "NestedBackup"});
		Require(OPT_GET("Path/Auto/Save")->GetString() == "?script/saved-autosave" && OPT_GET("Path/Auto/Backup")->GetString() == "?script/saved-backup",
				"Script-relative recovery persisted its local decoded directories into shared configuration");
		Pass("EditorRecoveryScriptRelativeDirectoriesUseLocalSourceTokenAndPreserveOwnerOnCancel");
		auto const working_directory = std::filesystem::current_path();
		auto const cwd_autosave = working_directory / "CwdAuto.2026-10-21-00-00-00.AUTOSAVE.ass";
		auto const cwd_backup = working_directory / "CwdBackup.ORIGINAL.ass";
		write_ass(cwd_autosave, "Untitled cwd autosave");
		write_ass(cwd_backup, "Untitled cwd original");
		auto const cwd_auto_bytes = ReadBytes(cwd_autosave);
		auto const cwd_backup_bytes = ReadBytes(cwd_backup);
		Require(editor->New() && ui_document.Path().empty() && !ui_document.IsModified(), "Could not prepare a clean untitled recovery owner");
		auto const untitled_revision = ui_document.Revision();
		auto const untitled_text = ui_document.ActiveText();
		OPT_SET("Path/Auto/Save")->SetString("");
		OPT_SET("Path/Auto/Backup")->SetString("");
		dialog = begin();
		std::vector<std::string> cwd_groups;
		cwd_groups.reserve(static_cast<std::size_t>(dialog->GetFiles()->GetItems().Count()));
		for (vl::vint index = 0; index < dialog->GetFiles()->GetItems().Count(); ++index)
			cwd_groups.push_back(FromGac(dialog->GetFiles()->GetItems().Get(index)->GetText()));
		Require(std::ranges::count(cwd_groups, "CwdAuto") == 1 && std::ranges::count(cwd_groups, "CwdBackup") == 1 &&
					std::ranges::count(cwd_groups, "WrongSibling") == 0,
				"Untitled recovery did not use cwd instead of the foreign global script directory");
		for (auto const& name : {"CwdAuto", "CwdBackup"}) {
			SelectRecoveryFile(name);
			Require(dialog->GetVersions()->GetItems().Count() == 1, "Untitled cwd recovery synthesized another version");
		}
		CompleteRecovery(false);
		Require(ui_document.Path().empty() && ui_document.Revision() == untitled_revision && ui_document.ActiveText() == untitled_text &&
					!ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !editor->HasDraft() && !editor->CommandsBlocked() &&
					!loader.IsLoading() && *recent.Get("Subtitle") == source_recent && errors.size() == source_errors &&
					scoped_paths.Decode("?script") == global_script && std::filesystem::current_path() == working_directory &&
					OPT_GET("Path/Auto/Save")->GetString().empty() && OPT_GET("Path/Auto/Backup")->GetString().empty() &&
					ReadBytes(cwd_autosave) == cwd_auto_bytes && ReadBytes(cwd_backup) == cwd_backup_bytes,
				"Untitled recovery Cancel changed its owner, history, MRU, configuration, cwd, global script token or candidate bytes");
		Pass("EditorRecoveryUntitledEmptyDirectoriesUseCwdAndCancelPreservesOwner");
		config::path = &paths;
		OPT_SET("Path/Auto/Save")->SetString("?user/autosave");
		OPT_SET("Path/Auto/Backup")->SetString("?user/autoback");
		editor->OpenPath(original_path);
		PumpInteractiveCompletion();
	}

	void PressArrow(GuiSinglelineTextBox *control, VKEY key) {
		GuiKeyEventArgs args(control->GetFocusableComposition());
		args.code = key;
		control->GetFocusableComposition()->GetEventReceiver()->keyDown.Execute(args);
		Require(args.handled, "A numeric field did not consume its arrow key");
	}

	void PressReturn(GuiSinglelineTextBox *control) {
		GuiKeyEventArgs args(control->GetFocusableComposition());
		args.code = VKEY::KEY_RETURN;
		control->GetFocusableComposition()->GetEventReceiver()->keyDown.Execute(args);
		Require(args.handled, "A dialogue metadata field ignored its Return key");
	}

	static std::vector<std::string> MetadataChoices(GuiComboBoxListControl *combo) {
		Require(combo != nullptr, "The document metadata combo is absent");
		std::vector<std::string> values;
		auto *items = combo->GetItemProvider();
		values.reserve(static_cast<std::size_t>(items->Count()));
		for (vl::vint index = 0; index < items->Count(); ++index)
			values.push_back(FromGac(items->GetTextValue(index)));
		return values;
	}

	void EditorActorEffectChoicesTrackWholeDocumentAndHistory() {
		{
			std::ofstream out("actor-effect.ass", std::ios::binary);
			out << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
			for (int row = 0; row < 200; ++row) {
				auto actor = row == 1 ? "語り手 🌏" : row == 2 || row == 3 ? "Alice"
												  : row == 198             ? "alice"
												  : row == 199             ? "آخر"
																		   : "";
				auto effect = row == 1 || row == 3 ? "scroll up" : row == 2 ? "効果 é🌏"
															   : row == 199 ? "遠い効果"
																			: "";
				out << (row == 1 ? "Comment: " : "Dialogue: ") << "0,0:00:01.00,0:00:02.00,Default," << actor << ",0000,0000,0000," << effect << ",row-" << row << '\n';
			}
			Require(static_cast<bool>(out), "Could not create the document metadata choices fixture");
		}
		ui_document.Load("actor-effect.ass");
		Require(ui_document.ApplyVisualSelection({0, 1, 2}, 0) && ui_document.ApplyFold(aegisub::gacui::SubtitleFoldAction::Create), "Cannot fold the metadata candidate source rows");
		Require(ui_document.ApplyVisualSelection({0, 198}, 0), "Cannot select separated metadata targets");
		editor->RefreshAfterVideoAlignment(true);
		auto *actor = editor->GetActorEditor();
		auto *effect = editor->GetEffectEditor();
		auto *actor_combo = editor->GetActorCombo();
		auto *effect_combo = editor->GetEffectCombo();
		std::vector<std::string> const actors{"語り手 🌏", "Alice", "alice", "آخر"};
		std::vector<std::string> const effects{"scroll up", "効果 é🌏", "遠い効果"};
		Require(ui_document.SourceToDisplayRow(1) < 0 && ui_document.SourceToDisplayRow(2) < 0 && MetadataChoices(actor_combo) == actors && MetadataChoices(effect_combo) == effects,
				"Choices did not include exact distinct nonempty values from folded, comment and offscreen source rows");
		std::vector<std::string> before;
		for (auto const& line : ui_document.ReadOnlyFile()->Events) before.push_back(line.GetEntryData());
		editor->GetLayerEditor()->LoadTextAndClearUndoRedo(L"7");
		Require(ui_document.ActiveLine()->Layer == 7, "Complete numeric input did not commit before choosing Actor and Effect drafts");
		auto const revision = ui_document.Revision();
		actor_combo->SetSelectedIndex(0);
		effect_combo->SetSelectedIndex(1);
		Require(actor->GetText() == ToGac("語り手 🌏") && effect->GetText() == ToGac("効果 é🌏") && ui_document.Revision() == revision && ui_document.ActiveLine()->Actor.get().empty() && ui_document.ActiveLine()->Layer == 7 && editor->GetLayerEditor()->GetText() == L"7",
				"Choosing document values bypassed the visible metadata draft contract");
		actor->LoadTextAndClearUndoRedo(ToGac("自由な演者 😀"));
		effect->LoadTextAndClearUndoRedo(ToGac("自由な効果 Ω"));
		PressReturn(actor);
		std::vector<std::string> committed;
		int row = 0;
		for (auto const& line : ui_document.ReadOnlyFile()->Events) {
			committed.push_back(line.GetEntryData());
			if (row == 0 || row == 198)
				Require(line.Actor.get() == "自由な演者 😀" && line.Effect.get() == "自由な効果 Ω" && line.Layer == 7, "Enter did not apply the exact free metadata to every selected row");
			else
				Require(line.GetEntryData() == before[row], "Metadata commit changed an unselected source row");
			++row;
		}
		Require(MetadataChoices(actor_combo) == std::vector<std::string>{"自由な演者 😀", "語り手 🌏", "Alice", "آخر"} && MetadataChoices(effect_combo) == std::vector<std::string>{"自由な効果 Ω", "scroll up", "効果 é🌏", "遠い効果"} && actor->GetText() == ToGac(ui_document.ActiveLine()->Actor.get()) && effect->GetText() == ToGac(ui_document.ActiveLine()->Effect.get()),
				"Committed choices retained a removed value or omitted the free input");
		Click(EditorAction::Undo);
		row = 0;
		for (auto const& line : ui_document.ReadOnlyFile()->Events) Require(line.GetEntryData() == before[row++], "One Undo did not restore all selected metadata values and unrelated fields");
		Require(MetadataChoices(actor_combo) == actors && MetadataChoices(effect_combo) == effects && actor->GetText().Length() == 0 && effect->GetText().Length() == 0 && ui_document.SelectedRows() == std::vector<int>({0, 198}) && ui_document.ActiveRow() == 0,
				"Undo did not restore document choices, active projection and selected identities");
		Click(EditorAction::Redo);
		row = 0;
		for (auto const& line : ui_document.ReadOnlyFile()->Events) Require(line.GetEntryData() == committed[row++], "One Redo did not restore the complete metadata transaction");
		Require(actor->GetText() == ToGac("自由な演者 😀") && effect->GetText() == ToGac("自由な効果 Ω") && MetadataChoices(actor_combo).front() == "自由な演者 😀", "Redo did not refresh exact metadata controls and choices");
		Pass("EditorActorEffectChoicesTrackWholeDocumentAndHistory");
	}

	void EditorActorEffectChoicesPreserveDraftSelectionAndRebind() {
		auto *actor = editor->GetActorEditor();
		auto *effect = editor->GetEffectEditor();
		auto *actor_combo = editor->GetActorCombo();
		auto *effect_combo = editor->GetEffectCombo();
		actor->LoadTextAndClearUndoRedo(ToGac("保留 draft 😀"));
		effect->LoadTextAndClearUndoRedo(ToGac("保留 effect é"));
		Require(ui_document.RunAutomation(ui_document.Revision(), [](AssFile& file) { file.Events.back().Actor = "更新された候補"; file.Events.back().Effect = "更新された効果"; file.Commit("metadata choices fixture", AssFile::COMMIT_DIAG_META); }), "Cannot update an unrelated metadata candidate");
		Require(actor->GetText() == ToGac("保留 draft 😀") && effect->GetText() == ToGac("保留 effect é") && MetadataChoices(actor_combo).back() == "更新された候補" && MetadataChoices(effect_combo).back() == "更新された効果",
				"Content-driven candidate refresh overwrote an uncommitted draft or retained stale choices");
		actor_combo->SetSelectedIndex(1);
		actor->LoadTextAndClearUndoRedo(ToGac("typed after choice"));
		GuiItemMouseEventArgs pick(actor_combo->GetContainedListControl()->GetBoundsComposition());
		pick.itemIndex = 1;
		pick.left = true;
		actor_combo->GetContainedListControl()->ItemLeftButtonDown.Execute(pick);
		Require(actor->GetText() == ToGac("語り手 🌏") && effect->GetText() == ToGac("保留 effect é"), "Reselecting the same suggestion failed to replace only its own draft");
		actor->LoadTextAndClearUndoRedo(ToGac("typed before keyboard choice"));
		auto const before_choose = ui_document.Revision();
		auto const before_committed = ui_document.CommittedRevision();
		auto const before_undo = ui_document.CanUndo(), before_redo = ui_document.CanRedo();
		auto *native = window->GetNativeWindow();
		bool return_handled = false, return_source_is_combo = false;
		std::ofstream observation("actor-effect-keyboard.tsv", std::ios::binary);
		observation << "phase\tactor\teffect\tcombo_index\tlist_index\tmenu_open\trevision\tcommitted_revision\tcan_undo\tcan_redo\tfocus_is_combo\tfocus_is_text\treturn_handled\treturn_source_is_combo\n";
		auto observe = [&](std::string_view phase) {
			observation << phase << '\t' << FromGac(actor->GetText()) << '\t' << FromGac(effect->GetText()) << '\t'
						<< actor_combo->GetSelectedIndex() << '\t' << actor_combo->GetContainedListControl()->GetSelectedItemIndex() << '\t' << actor_combo->GetSubMenuOpening() << '\t'
						<< ui_document.Revision() << '\t' << ui_document.CommittedRevision() << '\t' << ui_document.CanUndo() << '\t' << ui_document.CanRedo() << '\t'
						<< (window->GetGraphicsHost()->GetFocusedComposition() == actor_combo->GetFocusableComposition()) << '\t'
						<< (window->GetGraphicsHost()->GetFocusedComposition() == actor->GetFocusableComposition()) << '\t' << return_handled << '\t' << return_source_is_combo << '\n'
						<< std::flush;
			Require(static_cast<bool>(observation), "Could not record metadata keyboard observation");
		};
		auto& key_down = actor_combo->GetBoundsComposition()->GetEventReceiver()->keyDown;
		auto observe_key = key_down.AttachLambda([&](auto *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_RETURN) {
				return_handled = args.handled;
				return_source_is_combo = args.eventSource == actor_combo->GetFocusableComposition();
				observe("stock-return");
			}
		});
		auto detach_observer = agi::make_scope_exit([&] { key_down.Detach(observe_key); });
		aegisub::gacui::smoke::OwnedKeyIo io(*window);
		auto finish_choice_close = [&] {
			auto *popup = actor_combo->GetSubMenu();
			auto handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Metadata popup close exceeded its finite dispatch bound");
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			Require(!actor_combo->GetSubMenuOpening() && !popup->GetOpening(), "Metadata popup did not finish its actual native close transaction");
		};
		finish_choice_close();
		auto open_choices = [&] {
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			Require(!actor_combo->GetSubMenuOpening() && window->GetNativeWindow() == native && window->GetGraphicsHost()->SetFocus(actor->GetFocusableComposition()), "Cannot prepare the real metadata dropdown input owner");
			auto *host = actor_combo->GetSubMenuHost();
			auto bounds = host->GetBoundsComposition()->GetGlobalBounds();
			if (host == actor_combo)
				bounds.x1 = std::max(bounds.x1, actor->GetBoundsComposition()->GetGlobalBounds().x2);
			Require(bounds.Width() > 0 && bounds.Height() > 0, "The metadata dropdown has no exposed arrow allocation");
			Point point((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2);
			for (GuiGraphicsComposition *ancestor = host->GetBoundsComposition(); ancestor; ancestor = ancestor->GetParent()) {
				auto clip = ancestor->GetGlobalBounds();
				Require(point.x >= clip.x1 && point.y >= clip.y1 && point.x < clip.x2 && point.y < clip.y2, "The metadata arrow is clipped by its actual ancestor allocation");
			}
			auto device = native->Convert(point);
			auto client = native->GetClientSize();
			Require(device.x >= 0 && device.y >= 0 && device.x < client.x && device.y < client.y, "The metadata arrow lies outside its actual native client");
			io.Run(vl::WString(L"!LeftClick:") + vl::itow(point.x) + L"," + vl::itow(point.y));
			auto *popup = actor_combo->GetSubMenu();
			popup->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*popup);
			observe("arrow-opened");
			Require(actor_combo->GetSubMenuOpening() && popup->GetOpening() && popup->GetNativeWindow() && window->GetNativeWindow() == native && window->GetGraphicsHost()->GetFocusedComposition() == actor_combo->GetFocusableComposition(), "Native arrow input did not open the dropdown with its actual combo focus owner");
			auto list = actor_combo->GetContainedListControl()->GetBoundsComposition()->GetGlobalBounds();
			auto top_left = popup->GetNativeWindow()->Convert(Point(list.x1, list.y1));
			auto bottom_right = popup->GetNativeWindow()->Convert(Point(list.x2, list.y2));
			auto popup_client = popup->GetNativeWindow()->GetClientSize();
			Require(list.Width() > 0 && list.Height() > 0 && top_left.x >= 0 && top_left.y >= 0 && bottom_right.x <= popup_client.x && bottom_right.y <= popup_client.y, "The actual metadata list is not fully allocated inside its native popup client");
			Require(actor_combo->GetContainedListControl()->GetSelectedItemIndex() == -1, "Opening free input retained a stale selected suggestion");
		};
		open_choices();
		io.Run(L"!KeyPress:Home");
		observe("after-home");
		Require(actor_combo->GetContainedListControl()->GetSelectedItemIndex() == 0 && actor->GetText() == ToGac("typed before keyboard choice"), "Stock Home did not select the first suggestion while preserving its draft");
		io.Run(L"!KeyPress:Down");
		observe("before-accept");
		Require(actor_combo->GetContainedListControl()->GetSelectedItemIndex() == 1 && actor->GetText() == ToGac("typed before keyboard choice"), "Stock dropdown navigation changed the draft instead of its highlighted suggestion");
		io.Run(L"!KeyPress:Enter");
		finish_choice_close();
		observe("after-accept");
		Require(return_handled && return_source_is_combo && actor->GetText() == ToGac("語り手 🌏") && effect->GetText() == ToGac("保留 effect é") && ui_document.Revision() == before_choose, "Keyboard reselect of the same suggestion lost its draft or committed metadata");
		Require(!actor_combo->GetSubMenuOpening() && ui_document.CommittedRevision() == before_committed && ui_document.CanUndo() == before_undo && ui_document.CanRedo() == before_redo, "Suggestion acceptance did not close its popup or changed subtitle history");
		actor->LoadTextAndClearUndoRedo(ToGac("unmatched draft Ω"));
		return_handled = return_source_is_combo = false;
		open_choices();
		io.Run(L"!KeyPress:Enter");
		finish_choice_close();
		observe("after-unmatched-accept");
		Require(return_handled && return_source_is_combo && !actor_combo->GetSubMenuOpening() && actor->GetText() == ToGac("unmatched draft Ω") && effect->GetText() == ToGac("保留 effect é") && ui_document.Revision() == before_choose && ui_document.CommittedRevision() == before_committed && ui_document.CanUndo() == before_undo && ui_document.CanRedo() == before_redo, "Return without a highlighted suggestion changed a draft or committed metadata");
		actor->LoadTextAndClearUndoRedo(L"");
		effect->LoadTextAndClearUndoRedo(L"");
		PressReturn(effect);
		Require(ui_document.ActiveLine()->Actor.get().empty() && ui_document.ActiveLine()->Effect.get().empty() && actor->GetText() == ToGac(ui_document.ActiveLine()->Actor.get()) && effect->GetText() == ToGac(ui_document.ActiveLine()->Effect.get()) && MetadataChoices(actor_combo) == std::vector<std::string>{"語り手 🌏", "Alice", "更新された候補"}, "Empty free input did not clear selected metadata or left an empty/obsolete suggestion");
		Require(ui_document.ApplyVisualSelection({199}, 199), "Cannot move to the offscreen metadata source row");
		editor->RefreshAfterVideoAlignment(true);
		Require(actor->GetText() == ToGac("更新された候補") && effect->GetText() == ToGac("更新された効果"), "Changing active row did not project its metadata values");
		{
			std::ofstream out("actor-effect-rebound.ass", std::ios::binary);
			out << "[Script Info]\nScriptType: v4.00+\n[Events]\nDialogue: 0,0:00:03.00,0:00:04.00,Default,別の文書,0000,0000,0000,,新規\n";
			Require(static_cast<bool>(out), "Could not create the replacement metadata fixture");
		}
		ui_document.Load("actor-effect-rebound.ass");
		editor->RefreshAfterVideoAlignment(true);
		Require(MetadataChoices(actor_combo) == std::vector<std::string>{"別の文書"} && MetadataChoices(effect_combo).empty() && actor->GetText() == ToGac("別の文書") && effect->GetText().Length() == 0 && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo(),
				"Document replacement retained previous candidates, drafts or history");
		ui_document.New();
		editor->RefreshAfterVideoAlignment(true);
		Require(MetadataChoices(actor_combo).empty() && MetadataChoices(effect_combo).empty() && actor->GetText().Length() == 0 && effect->GetText().Length() == 0, "A new document retained prior metadata suggestions");
		Pass("EditorActorEffectChoicesPreserveDraftSelectionAndRebind");
	}

	void EditorMetadataControlsProjectEditAndUndoActiveRow() {
		auto *comment = editor->GetCommentCheck();
		auto *style = editor->GetStyleCombo();
		auto *actor = editor->GetActorEditor();
		auto *effect = editor->GetEffectEditor();
		auto *layer = editor->GetLayerEditor();
		auto *margin_l = editor->GetMarginEditor(0);
		auto *margin_r = editor->GetMarginEditor(1);
		auto *margin_v = editor->GetMarginEditor(2);
		auto *duration = editor->GetDurationEditor();
		auto *count = editor->GetCharCountLabel();
		Require(comment && style && actor && effect && layer && margin_l && margin_r && margin_v && duration && count,
				"The editor did not build its dialogue metadata controls");

		Open("unicode.ass");
		PumpCompletion();
		// Activate the first dialogue through the real grid hit path so the
		// controls must project the shared document rather than a local copy.
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.itemIndex = 0;
		click.left = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		Require(ui_document.ActiveRow() == 0 && ui_document.ActiveLine() && !ui_document.ActiveLine()->Comment,
				"The metadata fixture did not activate its first dialogue row");
		Require(!comment->GetSelected() && FromGac(actor->GetText()) == "語り手" && FromGac(effect->GetText()) == "scroll up" &&
					FromGac(layer->GetText()) == "2" && FromGac(margin_l->GetText()) == "11" && FromGac(margin_r->GetText()) == "22" &&
					FromGac(margin_v->GetText()) == "33",
				"The metadata controls did not project the active row's layer, actor, effect or margins");
		Require(style->GetSelectedIndex() == 1 && FromGac(duration->GetText()) == "0:00:03.33",
				"The metadata controls did not project the active row's style or duration");
		Require(FromGac(count->GetText()) == std::to_string(agi::MaxLineLength(ui_document.ActiveText(), agi::IGNORE_BLOCKS)),
				"The character counter did not measure the committed body under the default options");

		// Every field writes through the shared document and its history.
		comment->SetSelected(true);
		Require(ui_document.ActiveLine()->Comment && ui_document.IsModified() && ui_document.CanUndo(),
				"The comment control did not reach the shared document history");
		style->SetSelectedIndex(0);
		Require(ui_document.ActiveLine()->Style.get() == "Default", "The style control did not commit the chosen style");
		actor->LoadTextAndClearUndoRedo(ToGac("新しい演者"));
		effect->LoadTextAndClearUndoRedo(L"karaoke");
		layer->LoadTextAndClearUndoRedo(L"7");
		margin_l->LoadTextAndClearUndoRedo(L"44");
		margin_r->LoadTextAndClearUndoRedo(L"55");
		margin_v->LoadTextAndClearUndoRedo(L"-66");
		PressReturn(actor);
		Require(ui_document.ActiveLine()->Actor.get() == "新しい演者" && ui_document.ActiveLine()->Effect.get() == "karaoke" &&
					ui_document.ActiveLine()->Layer == 7 && ui_document.ActiveLine()->Margin == std::array<int, 3>{44, 55, -66},
				"Entering a metadata field did not commit its exact value");
		// wx spin bounds clamp instead of rejecting the value.
		layer->LoadTextAndClearUndoRedo(L"-5");
		PressReturn(layer);
		Require(ui_document.ActiveLine()->Layer == 0, "The layer control did not clamp a negative value");
		margin_r->LoadTextAndClearUndoRedo(L"999999");
		PressReturn(margin_r);
		Require(ui_document.ActiveLine()->Margin[1] == 10000, "The margin control did not clamp an out-of-range value");
		Require(ui_document.QueryRows(0, 1).rows.front().comment && ui_document.QueryRows(0, 1).rows.front().layer == 0 &&
					ui_document.QueryRows(0, 1).rows.front().style == "Default",
				"The grid projection did not observe the committed metadata");

		// The committed run coalesces into the one metadata transaction.
		Click(EditorAction::Undo);
		Require(!ui_document.ActiveLine()->Comment && ui_document.ActiveLine()->Style.get() == "注釈" &&
					ui_document.ActiveLine()->Actor.get() == "語り手" && ui_document.ActiveLine()->Effect.get() == "scroll up" &&
					ui_document.ActiveLine()->Layer == 2 && ui_document.ActiveLine()->Margin == std::array<int, 3>{11, 22, 33} && !ui_document.IsModified(),
				"One Undo did not restore the whole metadata transaction");
		Require(!comment->GetSelected() && FromGac(actor->GetText()) == "語り手" && FromGac(layer->GetText()) == "2",
				"Undo did not refresh the metadata controls");
		Pass("EditorMetadataControlsProjectEditAndUndoActiveRow");
	}

	// The toggle buttons rewrite ASS overrides through the shared tag editor, so
	// the state they invert comes from the block the caret actually reads: an
	// existing \u1 flips in place instead of gaining a duplicate tag, a selected
	// span gets the new value before it and the old value after it, and the
	// control ends up showing the document's text with the span still selected.
	void EditorStyleToggleButtonsEditSelectionAndUndo() {
		auto *bold = editor->GetButton(EditorAction::Bold);
		auto *italic = editor->GetButton(EditorAction::Italic);
		auto *underline = editor->GetButton(EditorAction::Underline);
		auto *strikeout = editor->GetButton(EditorAction::Strikeout);
		Require(bold && italic && underline && strikeout, "The editor did not build its style toggle buttons");
		Require(bold->GetTooltipControl() && underline->GetTooltipControl(), "A style toggle button carries no help text");

		WriteStyleOverrideFixture();
		Open("style-toggle.ass");
		PumpCompletion();
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.itemIndex = 0;
		click.left = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		auto *body = editor->GetTextEditor();
		std::string const original = R"({\u1}你好 🌏\N日本語, café)";
		Require(ui_document.ActiveRow() == 0 && ui_document.ActiveText() == original,
				"The style fixture did not activate the row carrying its override block");

		body->SetCaret(TextPos(0, 0), TextPos(0, 0));
		Click(EditorAction::Underline);
		Require(ui_document.ActiveText() == R"({\u0}你好 🌏\N日本語, café)" && FromGac(body->GetText()) == ui_document.ActiveText(),
				"The underline toggle did not invert the override under the caret or refresh the body control");
		RequireBookmark(ui_document, {.insertion_point = 0, .selection_start = 0, .selection_end = 0});
		Click(EditorAction::Underline);
		Require(ui_document.ActiveText() == original, "The second underline toggle did not restore the original override");

		// Units 5-7 are the two ideographs after the five-unit override block. The
		// italics write grows that block to eight units, so the same span is
		// bracketed by units 8-10 afterwards.
		body->SetCaret(TextPos(0, 5), TextPos(0, 7));
		Click(EditorAction::Italic);
		Require(ui_document.ActiveText() == R"({\u1\i1}你好{\i0} 🌏\N日本語, café)",
				"The italics toggle did not bracket the selected span with the new and previous values");
		RequireBookmark(ui_document, {.insertion_point = 10, .selection_start = 8, .selection_end = 10});
		Require(body->GetCaretBegin() == TextPos(0, 8) && body->GetCaretEnd() == TextPos(0, 10),
				"The body control kept its pre-toggle selection after the italics toggle");

		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == original && FromGac(body->GetText()) == original,
				"Undo did not restore the toggled override in both the document and the control");

		// A Ctrl-selection spreads one toggle across every selected row, including a
		// row with no override block, and one Undo reverses the whole set. The Ctrl-clicked
		// row becomes active, so the caret that addresses the tags is read from its text.
		GuiItemMouseEventArgs ctrl_click(editor->GetGrid()->GetBoundsComposition());
		ctrl_click.itemIndex = 2;
		ctrl_click.left = true;
		ctrl_click.ctrl = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(ctrl_click);
		Require(ui_document.ActiveRow() == 2 && ui_document.SelectedRows().size() == 2 && ui_document.ActiveText() == "Third row",
				"The style fixture did not spread its selection across two rows");
		body->SetCaret(TextPos(0, 0), TextPos(0, 0));
		Click(EditorAction::Strikeout);
		Require(ui_document.ActiveText() == R"({\s1}Third row)" &&
					ui_document.QueryRows(0, 1).rows.front().text == R"({\u1\s1}你好 🌏\N日本語, café)",
				"The strikeout toggle did not apply to every selected row");
		Require(FromGac(body->GetText()) == ui_document.ActiveText(),
				"The body control did not follow the multi-row toggle");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == "Third row" && ui_document.QueryRows(0, 1).rows.front().text == original,
				"One Undo did not restore every row written by the multi-row toggle");
		// Each toggle is its own undo entry, so the checks end with unsaved edits; queue
		// the discard the shutdown guard will ask for.
		Require(ui_document.IsModified(), "The style toggles left the document clean");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		OpenUnicodeOverrideFixture();
		std::array<std::string, 3> const unicode_original = {
			R"({\u1}你😀A日本é🌏 tail)", "kept comment", R"({\fnNoto Sans}é🌏B日本é🌏 tail)"};
		std::array<std::string, 3> const unicode_italic = {
			R"({\u1}你😀A{\i1}日本é🌏{\i0} tail)", "kept comment", R"({\fnNoto Sans}é🌏B{\i1}日本é🌏{\i0} tail)"};
		SubtitleTextSelection const before = {.insertion_point = 14, .selection_start = 9, .selection_end = 14};
		SubtitleTextSelection const after = {.insertion_point = 19, .selection_start = 14, .selection_end = 19};
		body->SetCaret(TextPos(0, 9), TextPos(0, 14));
		RequireUnicodeOverrideRows(unicode_original, before);
		Click(EditorAction::Italic);
		RequireUnicodeOverrideRows(unicode_italic, after);
		Click(EditorAction::Undo);
		Require(!ui_document.CanUndo() && !ui_document.IsModified(), "One native Unicode toggle Undo did not restore the clean fixture");
		RequireUnicodeOverrideRows(unicode_original, before);
		Click(EditorAction::Redo);
		Require(!ui_document.CanRedo() && ui_document.IsModified(), "One native Unicode toggle Redo did not restore its entire transaction");
		RequireUnicodeOverrideRows(unicode_italic, after);
		aegisub::gacui::smoke::CaptureWindow(*window, "editor-unicode-toggle.bmp");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorStyleToggleButtonsEditSelectionAndUndo");
	}

	void DrainMainThreadQueue() {
		for (;;) {
			agi::dispatch::Thunk task;
			{
				std::scoped_lock lock(pending_mutex);
				if (pending.empty())
					return;
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
		}
	}

	void TraceFontFlow(char const *action) {
		auto *dialog = editor->GetFontPickerDialog();
		bool const actual_open = dialog && dialog->GetWindow()->GetOpening();
		std::size_t queued;
		{
			std::scoped_lock lock(pending_mutex);
			queued = pending.size();
		}
		auto *color = editor->GetColorPickerDialog();
		std::ofstream trace("editor-font-flow.tsv", std::ios::app);
		trace << "action\t" << action << "\tdialog\t" << static_cast<bool>(dialog)
			  << "\tface\t" << (dialog ? FromGac(dialog->GetFaceEditor()->GetText()) : "")
			  << "\tsize\t" << (dialog ? FromGac(dialog->GetSizeEditor()->GetText()) : "")
			  << "\tstatus\t" << (dialog ? FromGac(dialog->GetStatusControl()->GetText()) : "")
			  << "\taccept-enabled\t" << (dialog && dialog->GetButton(FontPickerAction::Accept)->GetEnabled())
			  << "\tis-open\t" << (dialog && dialog->IsOpen()) << "\tactual-open\t" << actual_open
			  << "\tcompletion-pending\t" << (dialog && dialog->IsOpen() && !actual_open)
			  << "\tmain-queue\t" << queued << "\tcheck-attempt\t" << picker_retries
			  << "\tfont-button-enabled\t" << editor->GetButton(EditorAction::Font)->GetEnabled()
			  << "\towner-enabled\t" << window->GetEnabled() << "\tcommands-blocked\t" << editor->CommandsBlocked()
			  << "\tfont-command-enabled\t" << editor->QueryCommand("edit/font").enabled
			  << "\terrors-count\t" << errors.size() << "\tlatest-error\t" << (errors.empty() ? "" : errors.back())
			  << "\thas-draft\t" << editor->HasDraft() << "\tloader-loading\t" << loader.IsLoading()
			  << "\tactive-line\t" << static_cast<bool>(ui_document.ActiveLine()) << "\tselected-rows\t";
		for (auto row : ui_document.SelectedRows())
			trace << row << ',';
		trace << "\tcolor-is-open\t" << (color && color->IsOpen())
			  << "\tcolor-actual-open\t" << (color && color->GetWindow()->GetOpening()) << '\n';
		Require(static_cast<bool>(trace), "Could not write the font flow trace");
	}

	void StartFontFlow() {
		std::ofstream("editor-font-flow.tsv", std::ios::trunc).close();
		TraceFontFlow("before-font-click");
		Require(window->GetEnabled() && editor->QueryCommand("edit/font").enabled,
				"The font command was not ready after closing the colour picker");
		Click(EditorAction::Font);
		TraceFontFlow("after-font-click-original");
		auto *dialog = editor->GetFontPickerDialog();
		Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening(), "The font click did not open a live chooser");
		GetApplication()->DelayExecuteInMainThread([this] { FillAndAcceptFont(); }, 10);
		GetApplication()->DelayExecuteInMainThread([this] { FinishFontCheck(); }, 20);
	}

	void FillAndAcceptFont() {
		try {
			TraceFontFlow("fill-callback-original");
			auto *dialog = editor->GetFontPickerDialog();
			Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening(), "The font chooser was not open when its fill callback ran");
			dialog->GetFaceEditor()->LoadTextAndClearUndoRedo(ToGac("Times New Roman"));
			dialog->GetSizeEditor()->LoadTextAndClearUndoRedo(ToGac("28"));
			TraceFontFlow("filled-before-accept");
			auto *accept = dialog->GetButton(FontPickerAction::Accept);
			Require(accept->GetEnabled(), "The filled font chooser disabled Accept");
			GuiEventArgs event(accept->GetBoundsComposition());
			accept->Clicked.Execute(event);
			TraceFontFlow("after-accept-action");
			return;
		}
		catch (std::exception const& error) {
			ui_failure = error.what();
		}
		catch (agi::Exception const& error) {
			ui_failure = error.GetMessage();
		}
		dialogs->decisions.push_back(agi::InteractionResult::No);
		completed = true;
		window->Close();
	}

	void FinishFontCheck() {
		TraceFontFlow("check-callback-before-drain");
		DrainMainThreadQueue();
		TraceFontFlow("check-callback-after-drain");
		if (auto *dialog = editor->GetFontPickerDialog(); dialog && dialog->IsOpen() && picker_retries < 60) {
			++picker_retries;
			GetApplication()->DelayExecuteInMainThread([this] { FinishFontCheck(); }, 20);
			return;
		}
		try {
			auto *dialog = editor->GetFontPickerDialog();
			Require(dialog && !dialog->IsOpen(), "The font dialog stayed open after it was accepted");
			// The caret sits inside the row's existing override block, so both tags
			// join that block rather than opening a new one.
			Require(ui_document.ActiveText() == R"({\u1\fnTimes New Roman\fs28}你好 🌏\N日本語, café)",
					"The accepted font did not reach the shared document as one block");
			Require(FromGac(editor->GetTextEditor()->GetText()) == ui_document.ActiveText(),
					"The body control did not follow the accepted font");
			Pass("EditorFontButtonAppliesThroughTheDialog");
		}
		catch (std::exception const& error) {
			ui_failure = error.what();
		}
		catch (agi::Exception const& error) {
			ui_failure = error.GetMessage();
		}
		dialogs->decisions.push_back(agi::InteractionResult::No);
		completed = true;
		window->Close();
	}

	// The colour button opens a modal, but only after its click has waited out the
	// system double-click window: a second press on that button samples the colour
	// from the video instead. The entry is filled from a task that waits for the
	// deferred click, runs inside the modal's own loop, and the result is checked in
	// a later task once the modal's completion has reached the document.
	void EditorColorButtonAppliesThroughThePicker() {
		WriteStyleOverrideFixture();
		Open("style-toggle.ass");
		PumpCompletion();
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.itemIndex = 0;
		click.left = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		editor->GetTextEditor()->SetCaret(TextPos(0, 0), TextPos(0, 0));
		Require(editor->GetButton(EditorAction::ColorPrimary)->GetEnabled(),
				"The primary colour button was disabled for an active row");

		picker_pending = true;
		Click(EditorAction::ColorPrimary);
		FillDeferredColorPicker(0);
	}

	void FillDeferredColorPicker(int attempt) {
		try {
			auto *picker = editor->GetColorPickerDialog();
			if (picker && picker->IsOpen()) {
				picker->GetValueEditor()->SetFocused();
				Require(picker->GetWindow()->GetGraphicsHost()->GetFocusedComposition() == picker->GetValueEditor()->GetFocusableComposition(), "Could not focus the colour entry for native high-alpha input");
				aegisub::gacui::smoke::OwnedKeyIo picker_io(*picker->GetWindow());
				picker_io.Run(L"!KeyPress:Ctrl+A");
				picker_io.Run(L"!Type:&H332211&");
				picker->GetAlphaEditor(true)->SetFocused();
				picker_io.Run(L"!KeyPress:Ctrl+A");
				picker_io.Run(L"!Type:&HFF&");
				aegisub::gacui::smoke::CaptureWindow(*picker->GetWindow(), "color-ass-high-alpha.bmp");
				picker_io.Run(L"!KeyPress:Enter");
				GetApplication()->DelayExecuteInMainThread([this] { FinishPickerCheck(); }, 10);
				return;
			}
			// Bounded at several times the double-click window, so a click that never
			// defers into a dialog fails the smoke instead of waiting without end.
			Require(attempt < 100, "The deferred colour click never opened its picker");
			GetApplication()->DelayExecuteInMainThread([this, attempt] { FillDeferredColorPicker(attempt + 1); }, 20);
		}
		catch (std::exception const& error) {
			ui_failure = error.what();
		}
		catch (agi::Exception const& error) {
			ui_failure = error.GetMessage();
		}
		if (!ui_failure.empty()) {
			dialogs->decisions.push_back(agi::InteractionResult::No);
			completed = true;
			window->Close();
		}
	}

	void FinishPickerCheck() {
		DrainMainThreadQueue();
		// The document edit runs in the modal's completion callback, which the host
		// queue reaches only on a later turn. Retry a bounded number of times before
		// declaring the accept lost rather than sleeping on the GUI thread.
		if (auto *picker = editor->GetColorPickerDialog(); picker && picker->IsOpen() && picker_retries < 20) {
			++picker_retries;
			GetApplication()->DelayExecuteInMainThread([this] { FinishPickerCheck(); }, 20);
			return;
		}
		try {
			auto *picker = editor->GetColorPickerDialog();
			Require(picker && !picker->IsOpen(), "The colour picker stayed open after it was accepted");
			auto *body = editor->GetTextEditor();
			if (unicode_color_pending) {
				std::array<std::string, 3> const original = {
					R"({\u1}你😀A日本é🌏 tail)", "kept comment", R"({\fnNoto Sans}é🌏B日本é🌏 tail)"};
				std::array<std::string, 3> const colored = {
					R"({\u1}你😀A{\c&H332211&\1a&HFF&}日本é🌏 tail)", "kept comment", R"({\fnNoto Sans}é🌏B{\c&H332211&\1a&HFF&}日本é🌏 tail)"};
				SubtitleTextSelection const before = {.insertion_point = 9, .selection_start = 9, .selection_end = 9};
				SubtitleTextSelection const after = {.insertion_point = 21, .selection_start = 21, .selection_end = 21};
				RequireUnicodeOverrideRows(colored, after);
				Click(EditorAction::Undo);
				Require(!ui_document.CanUndo() && !ui_document.IsModified(), "One native Unicode colour Undo did not restore the clean fixture");
				RequireUnicodeOverrideRows(original, before);
				Click(EditorAction::Redo);
				Require(!ui_document.CanRedo() && ui_document.IsModified(), "One native Unicode colour Redo did not restore its entire transaction");
				RequireUnicodeOverrideRows(colored, after);
				aegisub::gacui::smoke::CaptureWindow(*window, "editor-unicode-color.bmp");
				Click(EditorAction::Undo);
				Open("style-toggle.ass");
				PumpCompletion();
				GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
				click.itemIndex = 0;
				click.left = true;
				editor->GetGrid()->ItemLeftButtonDown.Execute(click);
				body->SetCaret(TextPos(0, 0), TextPos(0, 0));
				Pass("EditorColorButtonAppliesThroughThePicker");
				StartFontFlow();
				return;
			}
			Require(ui_document.ActiveText() == R"({\u1\c&H332211&\1a&HFF&}你好 🌏\N日本語, café)" && FromGac(body->GetText()) == ui_document.ActiveText(),
					"The accepted colour did not reach both the shared document and the body control");
			Click(EditorAction::Undo);
			Require(ui_document.ActiveText() == R"({\u1}你好 🌏\N日本語, café)", "Undo did not restore the row after the picker edit");
			OpenUnicodeOverrideFixture();
			body->SetCaret(TextPos(0, 9), TextPos(0, 9));
			RequireUnicodeOverrideRows({R"({\u1}你😀A日本é🌏 tail)", "kept comment", R"({\fnNoto Sans}é🌏B日本é🌏 tail)"},
									   {.insertion_point = 9, .selection_start = 9, .selection_end = 9});
			unicode_color_pending = true;
			picker_retries = 0;
			Click(EditorAction::ColorPrimary);
			FillDeferredColorPicker(0);
			return;
		}
		catch (std::exception const& error) {
			ui_failure = error.what();
		}
		catch (agi::Exception const& error) {
			ui_failure = error.GetMessage();
		}
		// The accepted colour is unsaved work; queue the discard the shutdown
		// guard asks for.
		dialogs->decisions.push_back(agi::InteractionResult::No);
		completed = true;
		window->Close();
	}

	// The numeric fields carry wx's spin-control keyboard behaviour: Up and Down
	// step by the control's increment, write at once instead of waiting for Enter,
	// clamp at the bounds, and step from the row's value when the text is not a
	// number. The margin step comes from "Subtitle/Edit Box/Margin Spin Step",
	// whose default of one is what this checks.
	void EditorNumericFieldsStepWithArrowKeys() {
		Open("style-toggle.ass");
		PumpCompletion();
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.itemIndex = 0;
		click.left = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		auto *layer = editor->GetLayerEditor();
		auto *margin_l = editor->GetMarginEditor(0);
		Require(ui_document.ActiveLine()->Layer == 0 && ui_document.ActiveLine()->Margin[0] == 0,
				"The stepping fixture did not activate its zeroed row");

		PressArrow(layer, VKEY::KEY_UP);
		Require(ui_document.ActiveLine()->Layer == 1 && FromGac(layer->GetText()) == "1",
				"Up did not step and immediately commit the layer");
		PressArrow(layer, VKEY::KEY_DOWN);
		PressArrow(layer, VKEY::KEY_DOWN);
		Require(ui_document.ActiveLine()->Layer == 0,
				"The layer field did not clamp at its lower bound");

		layer->LoadTextAndClearUndoRedo(L"not a number");
		PressArrow(layer, VKEY::KEY_UP);
		Require(ui_document.ActiveLine()->Layer == 1 && FromGac(layer->GetText()) == "1",
				"A non-numeric entry did not step from the committed row value");

		layer->LoadTextAndClearUndoRedo(L"2147483646");
		PressArrow(layer, VKEY::KEY_UP);
		Require(ui_document.ActiveLine()->Layer == 2147483647 && layer->GetText() == L"2147483647",
				"Layer stepping did not reach the signed integer maximum");
		auto const boundary_entry = ui_document.ActiveLine()->GetEntryData();
		auto const boundary_revision = ui_document.Revision();
		PressArrow(layer, VKEY::KEY_UP);
		Require(ui_document.ActiveLine()->GetEntryData() == boundary_entry && layer->GetText() == L"2147483647" &&
					ui_document.Revision() == boundary_revision,
				"Layer maximum Up overflowed or created a no-op history transaction");
		PressArrow(layer, VKEY::KEY_DOWN);
		Require(ui_document.ActiveLine()->Layer == 2147483646 && layer->GetText() == L"2147483646",
				"Layer maximum Down did not step exactly once");

		PressArrow(margin_l, VKEY::KEY_UP);
		Require(ui_document.ActiveLine()->Margin[0] == 1 && ui_document.ActiveLine()->Margin[1] == 0,
				"Up did not step only the left margin");
		// The row keeps unsaved steps; the next test's Open discards them.
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorNumericFieldsStepWithArrowKeys");
	}

	void EditorNumericTypingCommitsSelectedMetadataWithoutReprojectingDrafts() {
		WriteFixture("numeric-input.ass");
		Open("numeric-input.ass");
		PumpCompletion();
		Require(ui_document.ApplyVisualSelection({0, 1}, 0), "Numeric input fixture could not select its Dialogue and Comment");
		editor->RefreshAfterVideoAlignment(true);
		std::vector<std::string> before;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			before.push_back(line.GetEntryData());
		auto *layer = editor->GetLayerEditor();
		auto *left = editor->GetMarginEditor(0);
		auto *right = editor->GetMarginEditor(1);
		auto *vertical = editor->GetMarginEditor(2);
		editor->GetActorEditor()->LoadTextAndClearUndoRedo(L"Pending actor");
		editor->GetEffectEditor()->LoadTextAndClearUndoRedo(L"Pending effect");
		editor->GetEndEditor()->LoadTextAndClearUndoRedo(L"invalid time");
		right->LoadTextAndClearUndoRedo(L"-");
		layer->SelectAll();
		layer->SetSelectionText(L"+0042");
		Require(ui_document.ActiveLine()->Layer == 42 && layer->GetText() == L"+0042" &&
					layer->GetCaretBegin() == TextPos(0, 5) && layer->GetCaretEnd() == TextPos(0, 5),
				"Complete numeric typing did not commit immediately without rewriting its raw text or caret");
		left->LoadTextAndClearUndoRedo(L"-10001");
		Require(ui_document.ActiveLine()->Margin == std::array<int, 3>{-10000, 22, 33} && left->GetText() == L"-10001" && right->GetText() == L"-" && layer->GetText() == L"+0042",
				"Live margin clamp rewrote raw input or discarded another pending numeric field");
		right->LoadTextAndClearUndoRedo(L"17");
		vertical->LoadTextAndClearUndoRedo(L"9");
		for (auto const& line : ui_document.ReadOnlyFile()->Events) {
			Require(line.Layer == 42 && line.Margin == std::array<int, 3>{-10000, 17, 9}, "Live fields did not broadcast the active committed margin triple to every selected row");
		}
		Require(editor->GetActorEditor()->GetText() == L"Pending actor" && editor->GetEffectEditor()->GetText() == L"Pending effect" &&
					editor->GetEndEditor()->GetText() == L"invalid time" && editor->HasDraft() && ui_document.ActiveLine()->Actor.get() == "語り手" &&
					ui_document.ActiveLine()->Effect.get() == "review" && ui_document.ActiveLine()->End == 4560,
				"Live numeric typing applied or discarded unrelated metadata or timing drafts");
		auto const revision = ui_document.Revision();
		for (auto const *invalid : {L"", L"-", L"bad", L"2147483648"}) {
			layer->LoadTextAndClearUndoRedo(invalid);
			Require(ui_document.Revision() == revision && ui_document.ActiveLine()->Layer == 42 && layer->GetText() == invalid,
					"Incomplete, invalid or unrepresentable numeric input committed or normalized text");
		}
		PressReturn(editor->GetActorEditor());
		Require(ui_document.ActiveLine()->Actor.get() == "Pending actor" && ui_document.ActiveLine()->Effect.get() == "Pending effect" &&
					!editor->HasDraft() && layer->GetText() == L"42" && left->GetText() == L"-10000",
				"Explicit Enter did not retain its distinct metadata refresh contract");
		Click(EditorAction::Undo);
		std::size_t row = 0;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			Require(line.GetEntryData() == before[row++], "One global Undo did not restore the coalesced numeric and Enter transaction");
		Require(!ui_document.CanUndo() && ui_document.CanRedo() && !ui_document.IsModified(), "Live numeric typing introduced an extra local history boundary");
		Require(ui_document.ApplyVisualSelection({1}, 0), "Numeric input fixture could not keep active outside selection");
		editor->RefreshAfterVideoAlignment(true);
		layer->LoadTextAndClearUndoRedo(L"8");
		Require(ui_document.ActiveLine()->Layer == 3 && ui_document.ReadOnlyFile()->Events.back().Layer == 8 && layer->GetText() == L"8" &&
					ui_document.SelectedRows() == std::vector<int>{1} && ui_document.ActiveRow() == 0,
				"Live numeric input appended the selection-external active row or reprojected its source value");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorNumericTypingCommitsSelectedMetadataWithoutReprojectingDrafts");
	}

	// Show Original reveals a read-only copy of the text the line had when it was
	// first selected, plus the four commands that act on it. The original is keyed to
	// the line, so navigating away and back keeps showing that text rather than the
	// edit currently on screen.
	void EditorShowOriginalRowEditsAndRestoresTheInitialText() {
		constexpr auto FixtureText = R"({\u1}你好 🌏\N日本語, café)";
		Open("style-toggle.ass");
		PumpCompletion();
		auto *check = editor->GetShowOriginalCheck();
		auto *original = editor->GetOriginalEditor();
		auto *body = editor->GetTextEditor();
		Require(check && original, "The editor did not build its original-text controls");
		Require(!original->GetVisible(), "The original editor was shown before its switch was set");
		auto const click_row = [&](int row) {
			GuiItemMouseEventArgs args(editor->GetGrid()->GetBoundsComposition());
			args.itemIndex = row;
			args.left = true;
			editor->GetGrid()->ItemLeftButtonDown.Execute(args);
		};
		auto const set_body = [&](vl::WString const& text) {
			body->SelectAll();
			body->SetSelectionText(text);
		};
		auto const click_original = [&](EditorAction action) {
			auto *button = editor->GetButton(action);
			Require(button->GetEnabled(), "An original-text command was disabled while its row was shown");
			GuiEventArgs event(button->GetBoundsComposition());
			button->Clicked.Execute(event);
		};

		click_row(0);
		check->SetSelected(true);
		Require(original->GetVisible(), "Setting the switch did not reveal the original editor");
		Require(FromGac(original->GetText()) == FixtureText, "The original editor did not show the line as first selected");

		set_body(L"Edited line");
		Require(ui_document.ActiveText() == "Edited line" && FromGac(original->GetText()) == FixtureText,
				"Editing the body changed the original text");
		click_original(EditorAction::Revert);
		Require(ui_document.ActiveText() == FixtureText && FromGac(body->GetText()) == FixtureText,
				"Revert did not restore the initial text in both the document and the control");
		click_original(EditorAction::Clear);
		Require(ui_document.ActiveText().empty() && FromGac(original->GetText()) == FixtureText,
				"Clear did not empty the line or kept the wrong original");
		set_body(L"{\\i1}translated text");
		click_original(EditorAction::ClearText);
		Require(ui_document.ActiveText() == R"({\i1})", "Clear Text did not leave the override tags");
		body->SetCaret(TextPos(0, 5), TextPos(0, 5));
		click_original(EditorAction::InsertOriginal);
		Require(ui_document.ActiveText() == R"({\i1}{\u1}你好 🌏\N日本語, café)", "Insert Original did not splice the initial text at the caret");
		auto const selection = ui_document.TextSelection();
		Require(selection.selection_start == 5 && selection.insertion_point > selection.selection_start,
				"Insert Original did not leave the selection over the text it inserted");

		click_row(2);
		Require(FromGac(original->GetText()) == "Third row", "The original editor did not follow the active line");
		// One line's original is cached and re-taken on every switch, as in wx, so
		// coming back shows what the line holds now rather than what it held before
		// the edits above.
		click_row(0);
		Require(FromGac(original->GetText()) == R"({\i1}{\u1}你好 🌏\N日本語, café)",
				"The original editor did not re-take the reselected line's text");

		check->SetSelected(false);
		Require(!original->GetVisible(), "Clearing the switch did not hide the original editor and its row");
		// The line keeps unsaved text; the next test's Open discards it.
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorShowOriginalRowEditsAndRestoresTheInitialText");
	}

	// A duration is relative, so writing one is not the same operation as writing a
	// start or an end: each selected row keeps its own start and only its end moves.
	// A start staged in its own field commits first, so the new end derives from the
	// value on screen rather than from the row's older start.
	void EditorDurationFieldMovesEachSelectedRowEnd() {
		Open("style-toggle.ass");
		PumpCompletion();
		auto *duration = editor->GetDurationEditor();
		auto *start = editor->GetStartEditor();
		auto const click_row = [&](int row, bool ctrl) {
			GuiItemMouseEventArgs args(editor->GetGrid()->GetBoundsComposition());
			args.itemIndex = row;
			args.left = true;
			args.ctrl = ctrl;
			editor->GetGrid()->ItemLeftButtonDown.Execute(args);
		};
		auto const range = [](std::int64_t first, std::int64_t last) { return std::optional{std::pair{first, last}}; };

		click_row(0, false);
		Require(FromGac(duration->GetText()) == "0:00:03.00", "The duration field did not project the active row's length");

		duration->LoadTextAndClearUndoRedo(L"0:00:05.00");
		PressReturn(duration);
		Require(ui_document.TimingRange(0) == range(1000, 6000) && ui_document.TimingRange(2) == range(7000, 8000),
				"Entering a duration did not move the active row's end while keeping its start");
		Require(FromGac(duration->GetText()) == "0:00:05.00", "The duration field did not keep the committed length");

		click_row(2, true);
		Require(ui_document.SelectedRows() == std::vector<int>{0, 2}, "The duration fixture did not spread its selection across two rows");
		duration->LoadTextAndClearUndoRedo(L"0:00:02.00");
		PressReturn(duration);
		Require(ui_document.TimingRange(0) == range(1000, 3000) && ui_document.TimingRange(2) == range(7000, 9000),
				"A duration did not move each selected row from its own start");
		Click(EditorAction::Undo);
		Require(ui_document.TimingRange(0) == range(1000, 6000) && ui_document.TimingRange(2) == range(7000, 8000),
				"One Undo did not restore both rows written by the duration");

		click_row(0, false);
		start->LoadTextAndClearUndoRedo(L"0:00:00.50");
		duration->LoadTextAndClearUndoRedo(L"0:00:01.50");
		PressReturn(duration);
		Require(ui_document.TimingRange(0) == range(500, 2000), "The duration was derived from the stale start, not the staged one");

		// The field takes the time format only; a bare count of milliseconds is
		// refused and leaves both the row and the entry untouched.
		auto const errors_before = errors.size();
		duration->LoadTextAndClearUndoRedo(L"1500");
		PressReturn(duration);
		Require(errors.size() == errors_before + 1 && ui_document.TimingRange(0) == range(500, 2000) && FromGac(duration->GetText()) == "1500",
				"A malformed duration was accepted or cleared its field");
		// The rows keep unsaved timing; the next test's Open discards them.
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorDurationFieldMovesEachSelectedRowEnd");
	}

	// The create-and-advance button is the one gesture that commits the staged times,
	// moves the selection past the end of the file and hands the caret back to the
	// body, so it is checked as a whole rather than through its parts.
	void EditorNextLineButtonCommitsDraftAndAdvances() {
		Open("style-toggle.ass");
		PumpCompletion();
		auto *button = editor->GetButton(EditorAction::NextLine);
		Require(button && button->GetEnabled(), "The create-and-advance button was unusable for an active row");
		// Work the last row so advancing from it has to create one.
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.itemIndex = 2;
		click.left = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		auto *start = editor->GetStartEditor();
		start->SetText(L"0:00:06.00");
		Require(editor->HasDraft() && ui_document.ActiveLine()->Start.GetMillisecond() == 7000,
				"The staged start reached the document before the button was used");

		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
		Require(ui_document.IsModified() && ui_document.RowCount() == 4 && ui_document.ActiveRow() == 3 &&
					ui_document.TimingRange(2) == std::optional{std::pair{std::int64_t{6000}, std::int64_t{8000}}} &&
					editor->GetTimingRange() == std::pair{std::int64_t{8000}, std::int64_t{11000}} &&
					window->GetGraphicsHost()->GetFocusedComposition() == editor->GetTextEditor()->GetFocusableComposition(),
				"The create-and-advance button did not commit, append, stage the default range and refocus");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorNextLineButtonCommitsDraftAndAdvances");
	}

	void EditorStructuralCommandsRespectSelectionDraftAndTextInput() {
		Open("style-toggle.ass");
		PumpCompletion();
		auto const click_row = [&](int row, bool ctrl = false) {
			GuiItemMouseEventArgs args(editor->GetGrid()->GetBoundsComposition());
			args.itemIndex = row;
			args.left = true;
			args.ctrl = ctrl;
			editor->GetGrid()->ItemLeftButtonDown.Execute(args);
		};
		click_row(0);
		auto const revision = ui_document.Revision();
		auto const committed_revision = ui_document.CommittedRevision();
		auto const first_id = ui_document.ActiveLine()->Id;
		for (auto const *name : {"edit/line/join/concatenate", "edit/line/join/keep_first", "edit/line/join/as_karaoke", "edit/line/join/with_line_breaks", "grid/swap"}) {
			Require(editor->QueryCommand(name).exists && !editor->QueryCommand(name).enabled,
					"A structural command was missing or enabled for only one selected row");
			Require(editor->ExecuteCommand(name) && ui_document.Revision() == revision && !ui_document.CanUndo(),
					"A rejected structural command changed the document or its history");
		}
		auto *body = editor->GetTextEditor();
		Require(window->GetGraphicsHost()->SetFocus(body->GetFocusableComposition()), "Cannot focus the body for native Select All");
		aegisub::gacui::smoke::OwnedKeyIo(*window).Run(L"!KeyPress:Ctrl+A");
		Require(ui_document.SelectedRows() == std::vector<int>{0} && ui_document.Revision() == revision &&
					body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, body->GetText().Length()),
				"Native body Ctrl-A selected subtitle rows or failed to select its text");
		Require(window->GetGraphicsHost()->SetFocus(editor->GetGrid()->GetFocusableComposition()), "Cannot focus the grid for row Select All");
		aegisub::gacui::smoke::OwnedKeyIo(*window).Run(L"!KeyPress:Ctrl+A");
		Require(ui_document.SelectedRows() == std::vector<int>({0, 1, 2}) && ui_document.ActiveLine()->Id == first_id &&
					ui_document.Revision() == revision + 1 && ui_document.CommittedRevision() == committed_revision &&
					!ui_document.CanUndo() && !ui_document.CanRedo() && !ui_document.IsModified(),
				"Grid Ctrl-A did not select every source row while preserving the active row and clean history");
		Require(!editor->QueryCommand("grid/swap").enabled && editor->QueryCommand("edit/line/join/with_line_breaks").enabled,
				"Swap or Join used the wrong selected-row count guard");
		click_row(0);
		click_row(2, true);
		auto const third_id = ui_document.ActiveLine()->Id;
		Require(editor->ExecuteCommand("grid/swap") && ui_document.QueryRows(0, 3).rows.front().text == "Third row" &&
					ui_document.ActiveLine()->Id == third_id && ui_document.SelectedRows() == std::vector<int>({0, 2}),
				"Swap did not preserve source selection and active identity across a noncontiguous reorder");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveLine()->Id == third_id && ui_document.ActiveRow() == 2 && !ui_document.IsModified(),
				"Swap Undo did not restore the source selection and clean checkpoint");
		Click(EditorAction::Redo);
		Click(EditorAction::Undo);
		click_row(2);
		std::string const split_text = "甲\xc2\xa0乙\t🌏";
		SetBody(split_text);
		editor->GetStartEditor()->SetText(L"0:00:07.50");
		Require(editor->HasDraft() && ui_document.TimingRange(2)->first == 7000,
				"The pending split timing was committed before the structural operation");
		Require(editor->ExecuteCommand("edit/line/split/by_whitespace") && ui_document.RowCount() == 5 &&
					ui_document.ActiveLine()->Id == third_id && ui_document.SelectedRows() == std::vector<int>({2, 3, 4}) && !editor->HasDraft(),
				"Unicode splitting did not reset the pending timing, preserve the active source or select every fragment");
		auto const split_rows = ui_document.QueryRows(2, 3).rows;
		Require(split_rows[0].text == "甲" && split_rows[1].text == "乙" && split_rows[2].text == "🌏" &&
					ui_document.TimingRange(2)->first == 7000 && ui_document.TimingRange(3) == ui_document.TimingRange(2) &&
					ui_document.TimingRange(4) == ui_document.TimingRange(2),
				"Unicode whitespace fragments lost their exact text or original timing");
		Click(EditorAction::Undo);
		Require(ui_document.RowCount() == 3 && ui_document.ActiveText() == split_text && ui_document.SelectedRows() == std::vector<int>{2},
				"A single split Undo did not restore its selected original and live body");
		Click(EditorAction::Redo);
		Require(ui_document.RowCount() == 5 && ui_document.ActiveLine()->Id == third_id,
				"Split Redo did not restore the fragment transaction and original active identity");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorStructuralCommandsRespectSelectionDraftAndTextInput");
	}

	void EditorCursorSplitModesTrackVideoReadinessAndNativeSelection() {
		using aegisub::gacui::DisplayedVideoFrame;
		using aegisub::gacui::SubtitleCursorSplitMode;
		Open("style-toggle.ass");
		PumpCompletion();
		auto *body = editor->GetTextEditor();
		SetBody("甲🌏 乙é尾");
		auto const source_id = ui_document.ActiveLine()->Id;
		auto const original_range = ui_document.TimingRange(0);
		body->SetCaret(TextPos(0, 3), TextPos(0, 6));
		ui_document.SetTextSelection({});
		editor->SetDisplayedVideoCallback({});
		Require(editor->QueryCommand("edit/line/split/preserve").enabled &&
					!editor->QueryCommand("edit/line/split/estimate").enabled && !editor->QueryCommand("edit/line/split/video").enabled,
				"Cursor split modes did not distinguish preserve from video-dependent strategies");
		Require(editor->SplitLineAtCursor(SubtitleCursorSplitMode::Preserve) && ui_document.RowCount() == 4 &&
					ui_document.ActiveLine()->Id == source_id && ui_document.SelectedRows() == std::vector<int>{0},
				"Preserve cursor split changed the active source identity or selected its clone");
		auto const rows = ui_document.QueryRows(0, 2).rows;
		Require(rows[0].text == "甲🌏" && rows[1].text == "乙é尾" &&
					ui_document.TimingRange(0) == original_range && ui_document.TimingRange(1) == original_range,
				"Preserve cursor split used the stale model bookmark, UTF-8 bytes or selection end instead of the native UTF-16 lower bound");
		Click(EditorAction::Undo);
		Require(ui_document.RowCount() == 3 && ui_document.ActiveText() == "甲🌏 乙é尾" &&
					body->GetCaretBegin() == TextPos(0, 3) && body->GetCaretEnd() == TextPos(0, 6),
				"Cursor split Undo did not restore its exact native selection bookmark");
		Click(EditorAction::Redo);
		Require(ui_document.RowCount() == 4 && ui_document.ActiveLine()->Id == source_id &&
					ui_document.SelectedRows() == std::vector<int>{0},
				"Cursor split Redo changed source identity or selection");
		Click(EditorAction::Undo);
		agi::vfr::Framerate fps(24.0);
		std::optional<DisplayedVideoFrame> frame = DisplayedVideoFrame{.frame = 48, .timecodes = &fps};
		auto reset_video = agi::make_scope_exit([this] { editor->SetDisplayedVideoCallback({}); });
		editor->SetDisplayedVideoCallback([&] { return frame; });
		Require(editor->QueryCommand("edit/line/split/estimate").enabled && editor->QueryCommand("edit/line/split/video").enabled,
				"Ready displayed video did not enable both dependent cursor strategies");
		frame->opening = true;
		editor->RefreshVideoCommandState();
		auto const revision = ui_document.Revision();
		Require(!editor->QueryCommand("edit/line/split/estimate").enabled && !editor->QueryCommand("edit/line/split/video").enabled &&
					!editor->SplitLineAtCursor(SubtitleCursorSplitMode::Video) && ui_document.Revision() == revision,
				"Opening video allowed a cursor split or changed shared history");
		frame->opening = false;
		frame->frame = std::numeric_limits<int>::max();
		editor->RefreshVideoCommandState();
		Require(!editor->QueryCommand("edit/line/split/video").enabled && !editor->SplitLineAtCursor(SubtitleCursorSplitMode::Video),
				"An unconvertible displayed frame reached cursor split timing conversion");
		frame->frame = 48;
		editor->RefreshVideoCommandState();
		body->SetCaret(TextPos(0, 3), TextPos(0, 3));
		Require(editor->SplitLineAtCursor(SubtitleCursorSplitMode::Video) &&
					ui_document.TimingRange(0)->second == fps.TimeAtFrame(48, agi::vfr::END) &&
					ui_document.TimingRange(1)->first == fps.TimeAtFrame(48, agi::vfr::END),
				"Video cursor split did not use the displayed frame's END time conversion");
		Click(EditorAction::Undo);
		body->SetCaret(TextPos(0, 3), TextPos(0, 3));
		Require(editor->SplitLineAtCursor(SubtitleCursorSplitMode::Estimate) && ui_document.TimingRange(0)->second == 2400 &&
					ui_document.TimingRange(1)->first == 2400,
				"Estimate cursor split did not preserve the shared multilingual byte-weighted timing contract");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorCursorSplitModesTrackVideoReadinessAndNativeSelection");
	}

	void EditorCursorSplitRefusesTimingDraftsAndIncompleteUnicode() {
		using aegisub::gacui::SubtitleCursorSplitMode;
		Open("style-toggle.ass");
		PumpCompletion();
		auto *body = editor->GetTextEditor();
		SetBody("甲🌏 乙é尾");
		body->SetCaret(TextPos(0, 3), TextPos(0, 3));
		editor->GetStartEditor()->SetText(L"0:00:01.50");
		auto const revision = ui_document.Revision();
		Require(editor->HasDraft() && !editor->QueryCommand("edit/line/split/preserve").enabled &&
					!editor->SplitLineAtCursor(SubtitleCursorSplitMode::Preserve) && ui_document.Revision() == revision &&
					ui_document.RowCount() == 3 && editor->GetStartEditor()->GetText() == L"0:00:01.50",
				"Cursor split silently applied or discarded a valid timing draft");
		editor->GetStartEditor()->SetText(L"invalid");
		Require(!editor->SplitLineAtCursor(SubtitleCursorSplitMode::Preserve) && ui_document.Revision() == revision &&
					editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid",
				"Cursor split mutated the document or rewrote an invalid timing draft");
		editor->GetStartEditor()->SetText(L"0:00:01.50");
		Require(editor->CommitTiming() && !editor->HasDraft() && editor->SplitLineAtCursor(SubtitleCursorSplitMode::Preserve),
				"Explicit draft Apply did not release the cursor split guard");
		Click(EditorAction::Undo);
		Require(ui_document.RowCount() == 3 && ui_document.TimingRange(0)->first == 1500,
				"One cursor split Undo also reverted the explicitly applied timing transaction");
		Click(EditorAction::Undo);
		Require(ui_document.TimingRange(0)->first == 1000 && ui_document.ActiveText() == "甲🌏 乙é尾",
				"The separate timing Undo lost the live Unicode text");
		Require(window->GetGraphicsHost()->SetFocus(body->GetFocusableComposition()), "Cannot focus cursor split's incomplete Unicode case");
		aegisub::gacui::smoke::OwnedKeyIo io(*window);
		io.Run(vl::WString(L"!Type:") + vl::WString::FromChar(static_cast<wchar_t>(0xD83D)));
		auto const incomplete_revision = ui_document.Revision();
		Require(!editor->QueryCommand("edit/line/split/preserve").enabled && !editor->SplitLineAtCursor(SubtitleCursorSplitMode::Preserve) &&
					ui_document.Revision() == incomplete_revision && ui_document.RowCount() == 3 && ui_document.ActiveText() == "甲🌏 乙é尾",
				"Cursor split accepted an incomplete native Unicode body or committed stale text");
		Require(window->GetGraphicsHost()->SetFocus(editor->GetStartEditor()->GetFocusableComposition()),
				"Cannot cancel cursor split's incomplete Unicode case");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorCursorSplitRefusesTimingDraftsAndIncompleteUnicode");
	}

	void EditorCursorSplitPreservesPendingMetadataUntilExplicitCommit() {
		using aegisub::gacui::DisplayedVideoFrame;
		using aegisub::gacui::SubtitleCursorSplitMode;
		Open("style-toggle.ass");
		PumpCompletion();
		SetBody("甲🌏 乙é尾");
		auto *body = editor->GetTextEditor();
		body->SetCaret(TextPos(0, 3), TextPos(0, 3));
		agi::vfr::Framerate fps(24.0);
		auto reset_video = agi::make_scope_exit([this] { editor->SetDisplayedVideoCallback({}); });
		editor->SetDisplayedVideoCallback([&] { return std::optional{DisplayedVideoFrame{.frame = 48, .timecodes = &fps}}; });
		auto const revision = ui_document.Revision();
		auto const committed_revision = ui_document.CommittedRevision();
		auto const source_id = ui_document.ActiveLine()->Id;
		auto const source_entry = ui_document.ActiveLine()->GetEntryData();
		auto *actor = editor->GetActorEditor();
		auto *effect = editor->GetEffectEditor();
		auto *layer = editor->GetLayerEditor();
		auto const source_margins = ui_document.ActiveLine()->Margin;
		for (auto const& [control, pending] : std::array{
				 std::pair{actor, ToGac("新しい演者 🌏")},
				 std::pair{effect, ToGac("効果 é🌏")},
				 std::pair{layer, vl::WString(L"7x")},
				 std::pair{editor->GetMarginEditor(0), vl::WString(L"44x")},
				 std::pair{editor->GetMarginEditor(1), vl::WString(L"-55x")},
				 std::pair{editor->GetMarginEditor(2), vl::WString(L"66x")},
				 std::pair{layer, vl::WString(L"-")},
				 std::pair{editor->GetMarginEditor(0), vl::WString(L"-")}}) {
			auto const original = control->GetText();
			control->LoadTextAndClearUndoRedo(pending);
			for (auto const& [name, mode] : std::array{
					 std::pair{"edit/line/split/estimate", SubtitleCursorSplitMode::Estimate},
					 std::pair{"edit/line/split/preserve", SubtitleCursorSplitMode::Preserve},
					 std::pair{"edit/line/split/video", SubtitleCursorSplitMode::Video}}) {
				Require(!editor->QueryCommand(name).enabled && editor->ExecuteCommand(name) && !editor->SplitLineAtCursor(mode),
						"Cursor split accepted pending metadata instead of requiring an explicit Enter commit");
				Require(control->GetText() == pending && ui_document.RowCount() == 3 && ui_document.ActiveLine()->Id == source_id &&
							ui_document.ActiveLine()->GetEntryData() == source_entry && ui_document.SelectedRows() == std::vector<int>{0} &&
							ui_document.Revision() == revision && ui_document.CommittedRevision() == committed_revision &&
							body->GetCaretBegin() == TextPos(0, 3) && body->GetCaretEnd() == TextPos(0, 3),
						"A refused metadata cursor split changed the document, history, identity, selection or visible draft");
			}
			control->LoadTextAndClearUndoRedo(original);
		}
		actor->LoadTextAndClearUndoRedo(ToGac("新しい演者 🌏"));
		effect->LoadTextAndClearUndoRedo(ToGac("効果 é🌏"));
		layer->LoadTextAndClearUndoRedo(L"7");
		editor->GetMarginEditor(0)->LoadTextAndClearUndoRedo(L"44");
		editor->GetMarginEditor(1)->LoadTextAndClearUndoRedo(L"-55");
		editor->GetMarginEditor(2)->LoadTextAndClearUndoRedo(L"66");
		PressReturn(actor);
		Require(ui_document.ActiveLine()->Actor.get() == "新しい演者 🌏" && ui_document.ActiveLine()->Effect.get() == "効果 é🌏" &&
					ui_document.ActiveLine()->Layer == 7 && ui_document.ActiveLine()->Margin == std::array<int, 3>{44, -55, 66} &&
					editor->QueryCommand("edit/line/split/preserve").enabled,
				"Explicit metadata Enter did not commit the complete fields or release the cursor split guard");
		body->SetCaret(TextPos(0, 3), TextPos(0, 3));
		Require(editor->SplitLineAtCursor(SubtitleCursorSplitMode::Preserve) && ui_document.RowCount() == 4,
				"Cursor split rejected explicitly committed metadata");
		auto const& clone = *std::next(ui_document.ReadOnlyFile()->Events.begin());
		Require(clone.Id != source_id && clone.Actor.get() == "新しい演者 🌏" && clone.Effect.get() == "効果 é🌏" &&
					clone.Layer == 7 && clone.Margin == std::array<int, 3>{44, -55, 66},
				"Cursor split cloned stale metadata instead of the explicitly committed values");
		Click(EditorAction::Undo);
		Require(ui_document.RowCount() == 3 && ui_document.ActiveLine()->Actor.get() == "新しい演者 🌏" &&
					ui_document.ActiveLine()->Effect.get() == "効果 é🌏" && ui_document.ActiveLine()->Layer == 7 &&
					ui_document.ActiveLine()->Margin == std::array<int, 3>{44, -55, 66} && ui_document.ActiveText() == "甲🌏 乙é尾",
				"One split Undo also reverted the explicitly committed metadata transaction");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveLine()->GetEntryData() == source_entry && ui_document.ActiveLine()->Margin == source_margins &&
					ui_document.ActiveText() == "甲🌏 乙é尾" && ui_document.ActiveLine()->Id == source_id,
				"The separate metadata Undo lost the original body, metadata or source identity");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorCursorSplitPreservesPendingMetadataUntilExplicitCommit");
	}

	void EditorFrameSplitRoutesUseSelectedSourcesAndRestoreNativeHistory() {
		using aegisub::gacui::DisplayedVideoFrame;
		using aegisub::subtitle_timing_ops::FrameSplitMode;
		Open("style-toggle.ass");
		PumpCompletion();
		SetBody("甲🌏 乙é尾");
		Require(ui_document.ApplyAutomationSelection({0, 2}, 1), "Cannot activate an unselected source for frame split");
		editor->RefreshAfterAutomation();
		auto *body = editor->GetTextEditor();
		Require(ui_document.SelectedRows() == std::vector<int>({0, 2}) && ui_document.ActiveRow() == 1 &&
					FromGac(body->GetText()) == "kept comment",
				"Frame split fixture did not project its actual unselected active row");
		body->SetCaret(TextPos(0, 8), TextPos(0, 2));
		auto const entries = [&] {
			std::vector<std::string> result;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				result.push_back(line.GetEntryData());
			return result;
		};
		auto const original = entries();
		std::array<int, 3> original_ids{};
		std::size_t index = 0;
		for (auto const& line : ui_document.ReadOnlyFile()->Events)
			original_ids[index++] = line.Id;
		agi::vfr::Framerate fps(24.0);
		auto reset_video = agi::make_scope_exit([this] { editor->SetDisplayedVideoCallback({}); });
		editor->SetDisplayedVideoCallback([&] { return std::optional{DisplayedVideoFrame{.frame = 48, .timecodes = &fps, .frame_count = 96, .presented = true}}; });
		for (auto const& [name, mode] : std::array{
				 std::pair{"edit/line/split/before", FrameSplitMode::Before},
				 std::pair{"edit/line/split/after", FrameSplitMode::After}}) {
			Require(editor->CanSplitSelectedLinesAtFrame() && editor->QueryCommand(name).enabled && editor->ExecuteCommand(name) &&
						ui_document.RowCount() == 5 && ui_document.SelectedRows() == std::vector<int>({1, 4}) && ui_document.ActiveRow() == 1,
					"Frame split command did not duplicate only its noncontiguous selected sources and select the first clone");
			auto const& lines = ui_document.ReadOnlyFile()->Events;
			auto const& first = lines.front();
			auto const& first_copy = *std::next(lines.begin());
			auto const& untouched = *std::next(lines.begin(), 2);
			auto const& third = *std::next(lines.begin(), 3);
			auto const& third_copy = lines.back();
			Require(first.Id == original_ids[0] && untouched.Id == original_ids[1] && third.Id == original_ids[2] &&
						first_copy.Id != first.Id && third_copy.Id != third.Id && first_copy.Id != third_copy.Id &&
						first.Text.get() == "甲🌏 乙é尾" && first_copy.Text.get() == first.Text.get() &&
						untouched.GetEntryData() == original[1] && third.GetEntryData() == original[2] &&
						third_copy.Text.get() == third.Text.get() && third_copy.Style.get() == third.Style.get() &&
						third_copy.Actor.get() == third.Actor.get() && third_copy.Margin == third.Margin,
					"Frame split changed the unselected active row, source identities, multilingual bodies or clone metadata");
			Require(first.Start.GetMillisecond() == 1000 && first.End.GetMillisecond() == fps.TimeAtFrame(mode == FrameSplitMode::Before ? 47 : 48, agi::vfr::END) &&
						first_copy.Start.GetMillisecond() == fps.TimeAtFrame(mode == FrameSplitMode::Before ? 48 : 49, agi::vfr::START) &&
						first_copy.End.GetMillisecond() == 4000 && third_copy.Start.GetMillisecond() == fps.TimeAtFrame(48, agi::vfr::START) &&
						third_copy.End.GetMillisecond() == fps.TimeAtFrame(48, agi::vfr::END) &&
						body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, 0),
					"Frame split lost its before/after frame boundary, outside-range single-frame clone or clone caret reset");
			auto const split = entries();
			auto const copy_id = first_copy.Id;
			Click(EditorAction::Undo);
			Require(entries() == original && ui_document.ActiveRow() == 1 && ui_document.SelectedRows() == std::vector<int>({0, 2}) &&
						body->GetCaretBegin() == TextPos(0, 8) && body->GetCaretEnd() == TextPos(0, 2),
					"One frame split Undo did not restore all source fields, selected identities and native reverse bookmark");
			Click(EditorAction::Redo);
			Require(entries() == split && ui_document.ActiveLine()->Id == copy_id && ui_document.SelectedRows() == std::vector<int>({1, 4}) &&
						body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, 0),
					"Frame split Redo did not restore clone selection, identity and zero bookmark");
			Click(EditorAction::Undo);
		}
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorFrameSplitRoutesUseSelectedSourcesAndRestoreNativeHistory");
	}

	void EditorFrameSplitGuardsPendingInputAndAcceptsFrameEndpoints() {
		using aegisub::gacui::DisplayedVideoFrame;
		using aegisub::subtitle_timing_ops::FrameSplitMode;
		agi::vfr::Framerate fps(24.0);
		agi::vfr::Framerate unloaded;
		std::optional<DisplayedVideoFrame> frame = DisplayedVideoFrame{.frame = 48, .timecodes = &fps, .frame_count = 96, .presented = true};
		auto reset_video = agi::make_scope_exit([this] { editor->SetDisplayedVideoCallback({}); });
		editor->SetDisplayedVideoCallback([&] { return frame; });
		Open("style-toggle.ass");
		WaitForCompletionPost();
		Require(loader.IsLoading() && !editor->CanSplitSelectedLinesAtFrame() && !editor->SplitSelectedLinesAtFrame(FrameSplitMode::Before),
				"Frame split accepted a loader-owned document");
		PumpCompletion();
		auto const revision = ui_document.Revision();
		auto const original = ui_document.ActiveLine()->GetEntryData();
		auto const denied = [&] {
			for (auto const& [name, mode] : std::array{
					 std::pair{"edit/line/split/before", FrameSplitMode::Before},
					 std::pair{"edit/line/split/after", FrameSplitMode::After}})
				Require(!editor->CanSplitSelectedLinesAtFrame() && !editor->QueryCommand(name).enabled && editor->ExecuteCommand(name) &&
							!editor->SplitSelectedLinesAtFrame(mode) && ui_document.RowCount() == 3 && ui_document.Revision() == revision &&
							ui_document.ActiveLine()->GetEntryData() == original,
						"A denied frame split changed source fields or shared history");
		};
		for (auto const& unavailable : std::array<std::optional<DisplayedVideoFrame>, 8>{
				 std::nullopt,
				 DisplayedVideoFrame{.frame = 48, .timecodes = nullptr, .frame_count = 96, .presented = true},
				 DisplayedVideoFrame{.frame = 48, .timecodes = &unloaded, .frame_count = 96, .presented = true},
				 DisplayedVideoFrame{.frame = -1, .timecodes = &fps, .frame_count = 96, .presented = true},
				 DisplayedVideoFrame{.frame = 48, .timecodes = &fps, .opening = true, .frame_count = 96, .presented = true},
				 DisplayedVideoFrame{.frame = std::numeric_limits<int>::max(), .timecodes = &fps, .frame_count = std::numeric_limits<int>::max(), .presented = true},
				 DisplayedVideoFrame{.frame = 96, .timecodes = &fps, .frame_count = 96, .presented = true},
				 DisplayedVideoFrame{.frame = 0, .timecodes = &fps, .frame_count = 0, .presented = true}}) {
			frame = unavailable;
			editor->RefreshVideoCommandState();
			denied();
		}
		frame = DisplayedVideoFrame{.frame = 48, .timecodes = &fps, .frame_count = 96, .presented = true};
		editor->SetExternalCommandsBlocked([] { return true; });
		editor->RefreshVideoCommandState();
		denied();
		editor->SetExternalCommandsBlocked({});
		for (auto const& [control, value] : std::array{
				 std::pair{editor->GetActorEditor(), ToGac("未確定 🌏")},
				 std::pair{editor->GetEffectEditor(), ToGac("効果 é")},
				 std::pair{editor->GetLayerEditor(), vl::WString(L"7x")},
				 std::pair{editor->GetMarginEditor(0), vl::WString(L"-")},
				 std::pair{editor->GetStartEditor(), vl::WString(L"0:00:01.50")},
				 std::pair{editor->GetStartEditor(), vl::WString(L"invalid")}}) {
			auto const old = control->GetText();
			control->LoadTextAndClearUndoRedo(value);
			denied();
			Require(control->GetText() == value, "Frame split discarded a pending metadata or timing field");
			control->LoadTextAndClearUndoRedo(old);
		}
		auto *body = editor->GetTextEditor();
		Require(window->GetGraphicsHost()->SetFocus(body->GetFocusableComposition()), "Cannot focus the frame split incomplete Unicode case");
		aegisub::gacui::smoke::OwnedKeyIo io(*window);
		io.Run(vl::WString(L"!Type:") + vl::WString::FromChar(static_cast<wchar_t>(0xD83D)));
		denied();
		Require(window->GetGraphicsHost()->SetFocus(editor->GetStartEditor()->GetFocusableComposition()), "Cannot cancel the frame split incomplete Unicode case");
		editor->GetActorEditor()->LoadTextAndClearUndoRedo(ToGac("確定 🌏"));
		PressReturn(editor->GetActorEditor());
		auto const committed = ui_document.ActiveLine()->GetEntryData();
		editor->GetStartEditor()->LoadTextAndClearUndoRedo(L"0:00:01.50");
		Require(editor->CommitTiming() && editor->SplitSelectedLinesAtFrame(FrameSplitMode::After),
				"Explicit field commits did not release frame split's pending-input guard");
		Require(std::next(ui_document.ReadOnlyFile()->Events.begin())->Actor.get() == "確定 🌏",
				"Frame split cloned metadata from before its explicit Enter commit");
		Click(EditorAction::Undo);
		Require(ui_document.RowCount() == 3 && ui_document.TimingRange(0)->first == 1500 && ui_document.ActiveLine()->Actor.get() == "確定 🌏",
				"Frame split Undo also reverted explicit metadata or timing commits");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveLine()->GetEntryData() == committed, "Timing Undo lost independently committed frame split metadata");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveLine()->GetEntryData() == original, "Metadata Undo did not restore the original frame split source fields");
		Require(ui_document.ApplyTiming(std::vector<aegisub::gacui::SubtitleTimingEdit>{{.row = 0, .start_ms = 0, .end_ms = 5000}}),
				"Cannot prepare a source spanning both loaded-video endpoints");
		editor->RefreshAfterAutomation();
		for (auto const& [current, mode] : std::array{std::pair{0, FrameSplitMode::Before}, std::pair{95, FrameSplitMode::After}}) {
			frame->frame = current;
			editor->RefreshVideoCommandState();
			Require(editor->CanSplitSelectedLinesAtFrame() && editor->SplitSelectedLinesAtFrame(mode), "A valid first or last video frame was disabled");
			auto const& source = ui_document.ReadOnlyFile()->Events.front();
			auto const& copy = *std::next(ui_document.ReadOnlyFile()->Events.begin());
			Require(source.Start.GetMillisecond() == 0 && source.End.GetMillisecond() == std::max(0, fps.TimeAtFrame(mode == FrameSplitMode::Before ? -1 : 95, agi::vfr::END)) &&
						copy.Start.GetMillisecond() == std::max(0, fps.TimeAtFrame(mode == FrameSplitMode::Before ? 0 : 96, agi::vfr::START)) &&
						copy.End.GetMillisecond() == 5000,
					"Frame endpoint split did not clamp the previous frame or extrapolate the next boundary through the real timecode API");
			Click(EditorAction::Undo);
		}
		Click(EditorAction::Undo);
		Pass("EditorFrameSplitGuardsPendingInputAndAcceptsFrameEndpoints");
	}

	void EditorFrameSplitRequiresPresentedFrameBeforeMutation() {
		using aegisub::gacui::DisplayedVideoFrame;
		using aegisub::subtitle_timing_ops::FrameSplitMode;
		Open("style-toggle.ass");
		PumpCompletion();
		agi::vfr::Framerate fps(24.0);
		DisplayedVideoFrame frame{.frame = 48, .timecodes = &fps, .frame_count = 96, .presented = false};
		auto reset_video = agi::make_scope_exit([this] { editor->SetDisplayedVideoCallback({}); });
		editor->SetDisplayedVideoCallback([&] { return std::optional{frame}; });
		auto const source = ui_document.ActiveLine()->GetEntryData();
		auto const source_id = ui_document.ActiveLine()->Id;
		auto *body = editor->GetTextEditor();
		body->SetCaret(TextPos(0, 5), TextPos(0, 7));
		auto const denied = [&] {
			auto const revision = ui_document.Revision();
			auto const committed_revision = ui_document.CommittedRevision();
			auto const undo = ui_document.CanUndo();
			auto const redo = ui_document.CanRedo();
			for (auto const& [name, mode] : std::array{
					 std::pair{"edit/line/split/before", FrameSplitMode::Before},
					 std::pair{"edit/line/split/after", FrameSplitMode::After}}) {
				Require(!editor->CanSplitSelectedLinesAtFrame() && !editor->QueryCommand(name).enabled &&
							editor->ExecuteCommand(name) && !editor->SplitSelectedLinesAtFrame(mode),
						"Frame split accepted an uploaded but unpresented frame or failed presentation");
				Require(ui_document.RowCount() == 3 && ui_document.ActiveLine()->Id == source_id && ui_document.ActiveLine()->GetEntryData() == source &&
							ui_document.SelectedRows() == std::vector<int>{0} && ui_document.Revision() == revision &&
							ui_document.CommittedRevision() == committed_revision && ui_document.CanUndo() == undo && ui_document.CanRedo() == redo &&
							body->GetCaretBegin() == TextPos(0, 5) && body->GetCaretEnd() == TextPos(0, 7),
						"A presentation-blocked frame split mutated source identity, selection, bookmark or history");
			}
		};
		denied();
		frame.presented = true;
		editor->RefreshVideoState();
		for (auto const *name : {"edit/line/split/before", "edit/line/split/after"})
			Require(editor->QueryCommand(name).enabled && editor->GetCommandButton(name)->GetEnabled(),
					"A drawn frame did not recover the mounted frame split commands");
		Require(editor->SplitSelectedLinesAtFrame(FrameSplitMode::Before) && ui_document.RowCount() == 4,
				"A presented frame was rejected by the frame split consumer");
		Click(EditorAction::Undo);
		frame.presented = false;
		editor->RefreshVideoState();
		denied();
		for (auto const *name : {"edit/line/split/before", "edit/line/split/after"})
			Require(!editor->GetCommandButton(name)->GetEnabled(), "An unpresented frame left the mounted split commands enabled");
		Pass("EditorFrameSplitRequiresPresentedFrameBeforeMutation");
	}

	void EditorKaraokeSplitReplacesSelectedSourcesAndRestoresNativeHistory() {
		auto *rows = dynamic_cast<GuiToolstripButton *>(editor->GetButton(EditorAction::Rows));
		Require(rows && rows->GetToolstripSubMenu(), "Karaoke fallback has no row menu");
		auto const& items = rows->GetToolstripSubMenu()->GetToolstripItems();
		auto const cursor_index = items.IndexOf(editor->GetCommandButton("edit/line/split/video"));
		Require(cursor_index >= 0 && items.IndexOf(editor->GetCommandButton("edit/line/split/by_karaoke")) == cursor_index + 1,
				"Karaoke fallback did not follow the existing cursor-split group");
		WriteKaraokeEditorFixture();
		Open("karaoke-editor.ass");
		PumpCompletion();
		editor->SetDisplayedVideoCallback({});
		Require(ui_document.ApplyAutomationSelection({0, 2, 3}, 1), "Cannot establish mixed karaoke selection with an active nonmember");
		editor->RefreshAfterAutomation();
		auto *body = editor->GetTextEditor();
		body->SetCaret(TextPos(0, 8), TextPos(0, 2));
		auto const entries = [&] {
			std::vector<std::pair<int, std::string>> result;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				result.emplace_back(line.Id, line.GetEntryData());
			return result;
		};
		auto const original = entries();
		std::vector<AssDialogueBase> const sources(ui_document.ReadOnlyFile()->Events.begin(), ui_document.ReadOnlyFile()->Events.end());
		Require(editor->CanSplitSelectedLinesByKaraoke() && editor->QueryCommand("edit/line/split/by_karaoke").enabled &&
					editor->ExecuteCommand("edit/line/split/by_karaoke") && ui_document.RowCount() == 7 &&
					ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>({0, 1, 2, 4, 5}),
				"Karaoke command required video, split a no-op row or failed to activate/select generated replacements");
		struct ExpectedSyllable {
			int row;
			int source;
			int start;
			int end;
			char const *text;
		};
		std::vector<int> generated_ids;
		for (auto const& expected : std::array{
				 ExpectedSyllable{.row = 0, .source = 0, .start = 1000, .end = 1500, .text = R"({\i1}甲🌏)"},
				 ExpectedSyllable{.row = 1, .source = 0, .start = 1500, .end = 2500, .text = "乙é"},
				 ExpectedSyllable{.row = 2, .source = 0, .start = 2500, .end = 4000, .text = "尾"},
				 ExpectedSyllable{.row = 4, .source = 2, .start = 7200, .end = 7500, .text = "日本"},
				 ExpectedSyllable{.row = 5, .source = 2, .start = 7500, .end = 8000, .text = "語"}}) {
			auto const& actual = *std::next(ui_document.ReadOnlyFile()->Events.begin(), expected.row);
			auto wanted = sources[static_cast<std::size_t>(expected.source)];
			wanted.Id = actual.Id;
			wanted.Start = expected.start;
			wanted.End = expected.end;
			wanted.Text = expected.text;
			Require(actual.GetEntryData() == AssDialogue(wanted).GetEntryData() &&
						std::ranges::none_of(sources, [&](auto const& source) { return source.Id == actual.Id; }) &&
						std::ranges::find(generated_ids, actual.Id) == generated_ids.end(),
					"Karaoke replacement lost literal text/timing, copied metadata/extradata, or fresh unique identity");
			generated_ids.push_back(actual.Id);
		}
		auto const split = entries();
		Require(split[3] == original[1] && split[6] == original[3] &&
					std::ranges::none_of(split, [&](auto const& line) { return line.first == original[0].first || line.first == original[2].first; }) &&
					FromGac(body->GetText()) == R"({\i1}甲🌏)" && editor->GetTimingRange() == std::pair{1000, 1500} &&
					body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, 0),
				"Karaoke command retained a replaced source, changed a plain/single syllable row or projected stale native controls");
		Click(EditorAction::Undo);
		Require(entries() == original && !ui_document.IsModified() && ui_document.ActiveRow() == 1 &&
					ui_document.SelectedRows() == std::vector<int>({0, 2, 3}) && FromGac(body->GetText()) == "kept comment" &&
					body->GetCaretBegin() == TextPos(0, 8) && body->GetCaretEnd() == TextPos(0, 2),
				"One karaoke Undo did not restore complete sources, saved checkpoint and native reverse selection");
		Click(EditorAction::Redo);
		Require(entries() == split && ui_document.ActiveLine()->Id == generated_ids.front() &&
					ui_document.SelectedRows() == std::vector<int>({0, 1, 2, 4, 5}) &&
					body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, 0),
				"Karaoke Redo did not restore the same generated identities, selection and native bookmark");
		Click(EditorAction::Undo);
		Pass("EditorKaraokeSplitReplacesSelectedSourcesAndRestoresNativeHistory");
	}

	void EditorKaraokeSplitGuardsDraftsAndKeepsNoOpHistory() {
		WriteKaraokeEditorFixture();
		Open("karaoke-editor.ass");
		WaitForCompletionPost();
		Require(loader.IsLoading() && !editor->CanSplitSelectedLinesByKaraoke() && !editor->SplitSelectedLinesByKaraoke(),
				"Karaoke split accepted a loader-owned document");
		PumpCompletion();
		editor->SetDisplayedVideoCallback({});
		auto *body = editor->GetTextEditor();
		body->SetCaret(TextPos(0, 12), TextPos(0, 5));
		auto const entries = [&] {
			std::vector<std::pair<int, std::string>> result;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				result.emplace_back(line.Id, line.GetEntryData());
			return result;
		};
		auto const original = entries();
		auto revision = ui_document.Revision();
		auto const committed_revision = ui_document.CommittedRevision();
		auto const undo = ui_document.CanUndo(), redo = ui_document.CanRedo();
		auto const unchanged = [&] {
			return entries() == original && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed_revision &&
				   ui_document.CanUndo() == undo && ui_document.CanRedo() == redo && !ui_document.IsModified();
		};
		auto const denied = [&] {
			auto const begin = body->GetCaretBegin(), end = body->GetCaretEnd();
			auto const active = ui_document.ActiveRow();
			auto const selected = ui_document.SelectedRows();
			Require(!editor->CanSplitSelectedLinesByKaraoke() && !editor->QueryCommand("edit/line/split/by_karaoke").enabled &&
						editor->ExecuteCommand("edit/line/split/by_karaoke") && !editor->SplitSelectedLinesByKaraoke() && unchanged() &&
						ui_document.ActiveRow() == active && ui_document.SelectedRows() == selected &&
						body->GetCaretBegin() == begin && body->GetCaretEnd() == end,
					"A refused karaoke split changed source data/identity, selection, native bookmark or history");
		};
		editor->SetExternalCommandsBlocked([] { return true; });
		denied();
		editor->SetExternalCommandsBlocked({});
		for (auto const& [control, value] : std::array{
				 std::pair{editor->GetActorEditor(), ToGac("未確定 🌏")},
				 std::pair{editor->GetEffectEditor(), ToGac("効果 é")},
				 std::pair{editor->GetLayerEditor(), vl::WString(L"7x")},
				 std::pair{editor->GetMarginEditor(0), vl::WString(L"-")},
				 std::pair{editor->GetStartEditor(), vl::WString(L"0:00:01.50")},
				 std::pair{editor->GetStartEditor(), vl::WString(L"invalid")}}) {
			auto const old = control->GetText();
			control->LoadTextAndClearUndoRedo(value);
			denied();
			Require(control->GetText() == value, "Karaoke split discarded a pending metadata or timing field");
			control->LoadTextAndClearUndoRedo(old);
		}
		Require(window->GetGraphicsHost()->SetFocus(body->GetFocusableComposition()), "Cannot focus karaoke split's incomplete Unicode case");
		aegisub::gacui::smoke::OwnedKeyIo(*window).Run(vl::WString(L"!Type:") + vl::WString::FromChar(static_cast<wchar_t>(0xD83D)));
		denied();
		Require(window->GetGraphicsHost()->SetFocus(editor->GetStartEditor()->GetFocusableComposition()), "Cannot cancel karaoke split's incomplete Unicode case");
		Require(ui_document.ApplyAutomationSelection({}, 0), "Cannot clear the karaoke selection");
		editor->RefreshAfterAutomation();
		revision = ui_document.Revision();
		denied();
		Require(ui_document.ApplyAutomationSelection({0}, -1), "Cannot clear the karaoke active row");
		editor->RefreshAfterAutomation();
		revision = ui_document.Revision();
		denied();
		Require(ui_document.ApplyAutomationSelection({1, 3}, 1), "Cannot select plain and single-syllable karaoke no-op sources");
		editor->RefreshAfterAutomation();
		revision = ui_document.Revision();
		body->SetCaret(TextPos(0, 5), TextPos(0, 2));
		Require(editor->CanSplitSelectedLinesByKaraoke() && editor->QueryCommand("edit/line/split/by_karaoke").enabled &&
					!editor->SplitSelectedLinesByKaraoke() && editor->ExecuteCommand("edit/line/split/by_karaoke") && unchanged() &&
					ui_document.ActiveRow() == 1 && ui_document.SelectedRows() == std::vector<int>({1, 3}) &&
					FromGac(body->GetText()) == "kept comment" && body->GetCaretBegin() == TextPos(0, 5) && body->GetCaretEnd() == TextPos(0, 2),
				"Karaoke availability parsed contents, or a no-op split committed history or changed source/selection/native input");
		Pass("EditorKaraokeSplitGuardsDraftsAndKeepsNoOpHistory");
	}

	void EditorVideoTimeInsertRoutesUsePresentedVfrStartAndNativeHistory() {
		using aegisub::gacui::DisplayedVideoFrame;
		auto *rows = dynamic_cast<GuiToolstripButton *>(editor->GetButton(EditorAction::Rows));
		Require(rows && rows->GetToolstripSubMenu(), "Video-time insertion fallback has no row menu");
		auto const& items = rows->GetToolstripSubMenu()->GetToolstripItems();
		auto const before_index = items.IndexOf(editor->GetCommandButton("subtitle/insert/before/videotime"));
		Require(before_index >= 0 && items.IndexOf(editor->GetCommandButton("subtitle/insert/after/videotime")) == before_index + 1 &&
					items.IndexOf(editor->GetButton(EditorAction::Duplicate)) == before_index + 2,
				"Video-time insertion fallback lost its before/after order immediately before Duplicate");
		Open("style-toggle.ass");
		PumpCompletion();
		Require(ui_document.ApplyAutomationSelection({0, 2}, 1), "Cannot activate an unselected video-time insertion source");
		editor->RefreshAfterAutomation();
		auto *body = editor->GetTextEditor();
		body->SetCaret(TextPos(0, 8), TextPos(0, 2));
		auto const entries = [&] {
			std::vector<std::pair<int, std::string>> result;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				result.emplace_back(line.Id, line.GetEntryData());
			return result;
		};
		auto const original = entries();
		agi::vfr::Framerate fps({0, 100, 200, 350, 500, 700, 900});
		auto reset_video = agi::make_scope_exit([this] { editor->SetDisplayedVideoCallback({}); });
		editor->SetDisplayedVideoCallback([&] { return std::optional{DisplayedVideoFrame{.frame = 3, .timecodes = &fps, .frame_count = 7, .presented = true}}; });
		for (auto const& [name, before] : std::array{
				 std::pair{"subtitle/insert/before/videotime", true},
				 std::pair{"subtitle/insert/after/videotime", false}}) {
			int const inserted_row = before ? 1 : 2;
			Require(editor->CanInsertLineAtVideoTime() && editor->QueryCommand(name).enabled && editor->ExecuteCommand(name) &&
						ui_document.RowCount() == 4 && ui_document.ActiveRow() == inserted_row &&
						ui_document.SelectedRows() == std::vector<int>{inserted_row},
					"Video-time insertion did not insert beside its active nonmember and select only the new row");
			auto const *inserted = ui_document.ActiveLine();
			int const inserted_id = inserted->Id;
			Require(inserted->Start.GetMillisecond() == 275 && inserted->End.GetMillisecond() == 3275 &&
						inserted->Style.get() == "Default" && !inserted->Comment && inserted->Layer == 0 &&
						inserted->Actor.get().empty() && inserted->Effect.get().empty() && inserted->Text.get().empty() &&
						inserted->Margin == std::array<int, 3>{0, 0, 0} && inserted->ExtradataIds.get().empty(),
					"Video-time insertion used raw/END/CFR time, cloned comment metadata or lost the configured default duration");
			auto expected = original;
			expected.insert(expected.begin() + inserted_row, {inserted_id, inserted->GetEntryData()});
			Require(entries() == expected && std::ranges::none_of(original, [inserted_id](auto const& line) { return line.first == inserted_id; }) &&
						body->GetText().Length() == 0 && body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, 0) &&
						editor->GetTimingRange() == std::pair{275, 3275},
					"Video-time insertion changed an original row/identity or failed to project fresh body and timing controls");
			Click(EditorAction::Undo);
			Require(entries() == original && ui_document.ActiveRow() == 1 && ui_document.SelectedRows() == std::vector<int>({0, 2}) &&
						body->GetCaretBegin() == TextPos(0, 8) && body->GetCaretEnd() == TextPos(0, 2) && !ui_document.IsModified(),
					"One video-time insertion Undo did not restore the saved source, selection and native reverse bookmark");
			Click(EditorAction::Redo);
			Require(entries() == expected && ui_document.ActiveLine()->Id == inserted_id && ui_document.SelectedRows() == std::vector<int>{inserted_row} &&
						body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, 0),
					"Video-time insertion Redo did not restore the same new line identity and native bookmark");
			Click(EditorAction::Undo);
		}
		Pass("EditorVideoTimeInsertRoutesUsePresentedVfrStartAndNativeHistory");
	}

	void EditorVideoTimeInsertGuardsPreserveDraftsSourceAndHistory() {
		using aegisub::gacui::DisplayedVideoFrame;
		agi::vfr::Framerate fps({0, 100, 200, 350, 500, 700, 900});
		agi::vfr::Framerate unloaded;
		std::optional<DisplayedVideoFrame> frame = DisplayedVideoFrame{.frame = 3, .timecodes = &fps, .frame_count = 7, .presented = true};
		auto reset_video = agi::make_scope_exit([this] { editor->SetDisplayedVideoCallback({}); });
		editor->SetDisplayedVideoCallback([&] { return frame; });
		Open("style-toggle.ass");
		WaitForCompletionPost();
		Require(loader.IsLoading() && !editor->CanInsertLineAtVideoTime() && !editor->InsertLineAtVideoTime(true) && !editor->InsertLineAtVideoTime(false),
				"Video-time insertion accepted a loader-owned document");
		PumpCompletion();
		auto *body = editor->GetTextEditor();
		body->SetCaret(TextPos(0, 9), TextPos(0, 5));
		auto const entries = [&] {
			std::vector<std::pair<int, std::string>> result;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				result.emplace_back(line.Id, line.GetEntryData());
			return result;
		};
		auto const original = entries();
		auto const revision = ui_document.Revision();
		auto const committed_revision = ui_document.CommittedRevision();
		auto const undo = ui_document.CanUndo(), redo = ui_document.CanRedo();
		auto const denied = [&] {
			auto const begin = body->GetCaretBegin(), end = body->GetCaretEnd();
			editor->RefreshVideoCommandState();
			for (auto const& [name, before] : std::array{
					 std::pair{"subtitle/insert/before/videotime", true},
					 std::pair{"subtitle/insert/after/videotime", false}}) {
				Require(!editor->CanInsertLineAtVideoTime() && !editor->QueryCommand(name).enabled && editor->ExecuteCommand(name) &&
							!editor->InsertLineAtVideoTime(before),
						"Video-time insertion accepted unavailable video or pending input");
				Require(entries() == original && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{0} &&
							ui_document.Revision() == revision && ui_document.CommittedRevision() == committed_revision &&
							ui_document.CanUndo() == undo && ui_document.CanRedo() == redo && !ui_document.IsModified() &&
							body->GetCaretBegin() == begin && body->GetCaretEnd() == end,
						"A refused video-time insertion changed source data/identity, selection, native bookmark or history");
			}
		};
		for (auto const& unavailable : std::array<std::optional<DisplayedVideoFrame>, 10>{
				 std::nullopt,
				 DisplayedVideoFrame{.frame = 3, .timecodes = nullptr, .frame_count = 7, .presented = true},
				 DisplayedVideoFrame{.frame = 3, .timecodes = &unloaded, .frame_count = 7, .presented = true},
				 DisplayedVideoFrame{.frame = -1, .timecodes = &fps, .frame_count = 7, .presented = true},
				 DisplayedVideoFrame{.frame = 3, .timecodes = &fps, .opening = true, .frame_count = 7, .presented = true},
				 DisplayedVideoFrame{.frame = std::numeric_limits<int>::max(), .timecodes = &fps, .frame_count = std::numeric_limits<int>::max(), .presented = true},
				 DisplayedVideoFrame{.frame = 7, .timecodes = &fps, .frame_count = 7, .presented = true},
				 DisplayedVideoFrame{.frame = 8, .timecodes = &fps, .frame_count = 7, .presented = true},
				 DisplayedVideoFrame{.frame = 0, .timecodes = &fps, .frame_count = 0, .presented = true},
				 DisplayedVideoFrame{.frame = 3, .timecodes = &fps, .frame_count = 7, .presented = false}}) {
			frame = unavailable;
			denied();
		}
		frame = DisplayedVideoFrame{.frame = 3, .timecodes = &fps, .frame_count = 7, .presented = true};
		editor->SetExternalCommandsBlocked([] { return true; });
		denied();
		editor->SetExternalCommandsBlocked({});
		for (auto const& [control, value] : std::array{
				 std::pair{editor->GetActorEditor(), ToGac("未確定 🌏")},
				 std::pair{editor->GetEffectEditor(), ToGac("効果 é")},
				 std::pair{editor->GetLayerEditor(), vl::WString(L"7x")},
				 std::pair{editor->GetMarginEditor(0), vl::WString(L"-")},
				 std::pair{editor->GetStartEditor(), vl::WString(L"0:00:01.50")},
				 std::pair{editor->GetStartEditor(), vl::WString(L"invalid")}}) {
			auto const old = control->GetText();
			control->LoadTextAndClearUndoRedo(value);
			denied();
			Require(control->GetText() == value, "Video-time insertion discarded a pending metadata or timing field");
			control->LoadTextAndClearUndoRedo(old);
		}
		Require(window->GetGraphicsHost()->SetFocus(body->GetFocusableComposition()), "Cannot focus video-time insertion's incomplete Unicode case");
		aegisub::gacui::smoke::OwnedKeyIo(*window).Run(vl::WString(L"!Type:") + vl::WString::FromChar(static_cast<wchar_t>(0xD83D)));
		denied();
		Require(window->GetGraphicsHost()->SetFocus(editor->GetStartEditor()->GetFocusableComposition()), "Cannot cancel video-time insertion's incomplete Unicode case");
		editor->RefreshVideoCommandState();
		Require(editor->CanInsertLineAtVideoTime() && editor->QueryCommand("subtitle/insert/before/videotime").enabled &&
					editor->QueryCommand("subtitle/insert/after/videotime").enabled,
				"Resolved input and a drawn frame did not recover video-time insertion commands");
		Pass("EditorVideoTimeInsertGuardsPreserveDraftsSourceAndHistory");
	}

	// wx hands Enter in the dialogue body to create-and-advance and leaves the
	// line break to a typed \N, so the key has to reach the hotkey table while
	// every single-line field keeps its own Enter commit.
	void EditorEnterInBodyCreatesAndAdvances() {
		Open("style-toggle.ass");
		PumpCompletion();
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.itemIndex = 0;
		click.left = true;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		auto *body = editor->GetTextEditor();
		Require(window->GetGraphicsHost()->SetFocus(body->GetFocusableComposition()), "Cannot focus the body for native Enter");
		auto const text = ui_document.ActiveText();
		auto const range = ui_document.TimingRange(0).value();
		editor->GetStartEditor()->SetText(L"0:00:02.00");
		Require(editor->HasDraft(), "The staged start did not become a timing draft");

		aegisub::gacui::smoke::OwnedKeyIo(*window).Run(L"!KeyPress:Enter");
		Require(!editor->HasDraft() && ui_document.ActiveRow() == 1 && ui_document.RowCount() == 3,
				"Enter in the body did not commit the staged timing and advance");
		Require(ui_document.QueryRows(0, 1).rows.front().text == text, "Enter in the body still inserted a line break into the row's text");
		Require(ui_document.TimingRange(0) == std::optional{std::pair{std::int64_t{2000}, range.second}},
				"Enter in the body did not commit the staged start, or moved the end it should have left alone");
		Require(FromGac(body->GetText()) == ui_document.ActiveText(), "Enter in the body left the editor showing the previous row");
		// The time fields are single-line editors, so their Enter stays local: it
		// commits the staged range and must not move the selection.
		editor->GetStartEditor()->SetText(L"0:00:03.00");
		Require(window->GetGraphicsHost()->SetFocus(editor->GetStartEditor()->GetFocusableComposition()), "Cannot focus a time field for native Enter");
		aegisub::gacui::smoke::OwnedKeyIo io(*window);
		io.Run(L"!KeyPress:Enter");
		Require(!editor->HasDraft() && ui_document.ActiveRow() == 1 && ui_document.TimingRange(1)->first == 3000,
				"Enter in a time field stopped committing only its own staged timing");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("EditorEnterInBodyCreatesAndAdvances");
	}

	// The colour buttons write through the shared colour path, so the seed, the
	// alpha that appears only when it changes, and the caret that parks past the
	// written tag all follow the same rules the wx commands use.
	void ModelColorTargetPreservesSelectionAlphaAndHistory() {
		WriteStyleOverrideFixture();
		std::string const first = "你😀{\\c&H0000FF&\\alpha&H80&}red{\\c&HFF0000&}blue";
		std::string const third = "你😀{\\c&H0000FF&\\alpha&H80&}other{\\c&HFF0000&}tail";
		std::string const first_changed = "你😀{\\c&H00FF00&\\alpha&H80&}red{\\c&HFF0000&}blue";
		std::string const third_changed = "你😀{\\c&H00FF00&\\alpha&H80&}other{\\c&HFF0000&}tail";
		auto fixture = ReadBytes("style-toggle.ass");
		auto const old_first = fixture.find(R"({\u1}你好 🌏\N日本語, café)");
		Require(old_first != std::string::npos, "Colour-target fixture lost its literal source row");
		fixture.replace(old_first, std::string_view(R"({\u1}你好 🌏\N日本語, café)").size(), first);
		fixture.replace(fixture.find("Third row"), std::string_view("Third row").size(), third);
		{
			std::ofstream file("color-target.ass", std::ios::binary);
			file << fixture;
			Require(static_cast<bool>(file), "Could not write the isolated colour-target fixture");
		}
		SubtitleDocument target;
		target.Load("color-target.ass");
		target.SelectMouse(0);
		target.SelectMouse(2, {.ctrl = true});
		target.SelectMouse(0, {.alt = true});
		SubtitleTextSelection const before{.insertion_point = 43, .selection_start = 47, .selection_end = 43};
		target.SetTextSelection(before);
		auto const source = target.ReadOnlyFile();
		auto const revision = target.Revision();
		auto const committed = target.CommittedRevision();
		std::vector<AssDialogueBase> const rows(source->Events.begin(), source->Events.end());
		auto check_rows = [&](std::string const& one, std::string const& three) {
			Require(target.ReadOnlyFile() == source && target.ActiveRow() == 0 && target.SelectedRows() == std::vector<int>({0, 2}) && target.RowCount() == 3,
					"Explicit colour position changed the document or selected/active owners");
			std::size_t index = 0;
			for (auto const& row : target.ReadOnlyFile()->Events) {
				AssDialogue expected(rows[index]);
				if (index == 0) expected.Text = one;
				if (index == 2) expected.Text = three;
				Require(row.Id == expected.Id && row.GetEntryData() == expected.GetEntryData(), "Explicit colour position changed another token, row or event metadata");
				++index;
			}
			Require(ReadBytes("color-target.ass") == fixture, "Explicit colour position implicitly saved the source");
		};
		Require(first.find("0000FF") == 12 && ToGac(first).Length() == 47, "Independent colour byte/UTF-16 oracle no longer describes the literal");
		auto const current = target.EffectiveColorAtCaret(ColorSlot::Primary);
		Require(current && *current == agi::Color(0, 0, 255, 0x80), "Colour-target control caret does not read the later blue tag");
		auto const picked = target.EffectiveColorAtPosition(ColorSlot::Primary, 8);
		Require(picked && *picked == agi::Color(255, 0, 0, 0x80), "Explicit colour target still seeded from the unrelated caret");
		check_rows(first, third);
		RequireBookmark(target, before);
		Require(target.Revision() == revision && target.CommittedRevision() == committed && !target.IsModified() && !target.CanUndo() && !target.CanRedo(),
				"Reading or cancelling a colour target changed revision, dirty or history");
		Pass("ModelColorTargetReadAndCancelPreserveOwner");
		Require(!target.ApplyColorOverrideAtPosition(ColorSlot::Primary, *picked, 8), "An unchanged explicit colour target created a transaction");
		check_rows(first, third);
		RequireBookmark(target, before);
		Require(!target.IsModified() && !target.CanUndo() && !target.CanRedo() && target.Revision() == revision,
				"An unchanged explicit colour target changed the document checkpoint");
		Pass("ModelColorTargetNoopPreservesBookmarkAndHistory");
		Require(target.ApplyColorOverrideAtPosition(ColorSlot::Primary, agi::Color(0, 255, 0, 0x80), 8), "Explicit colour target did not commit");
		check_rows(first_changed, third_changed);
		SubtitleTextSelection const after{.insertion_point = 15, .selection_start = 15, .selection_end = 15};
		RequireBookmark(target, after);
		Require(target.IsModified() && target.CanUndo() && !target.CanRedo(), "Explicit colour target did not own one global transaction");
		Require(target.Undo() && !target.CanUndo() && !target.IsModified(), "Explicit colour target did not undo in one transaction");
		check_rows(first, third);
		RequireBookmark(target, before);
		Require(target.Redo() && !target.CanRedo() && target.IsModified(), "Explicit colour target did not redo in one transaction");
		check_rows(first_changed, third_changed);
		RequireBookmark(target, after);
		Pass("ModelColorTargetCommitsSelectedRowsAndExactHistory");
	}

	void ModelColorOverrideWritesColorAlphaAndCaret() {
		WriteStyleOverrideFixture();
		// The colour entry is the only place these forms are read, so the accepted
		// spellings and the refusals are checked here rather than through a modal.
		auto const round_trip = ParseColorText(FormatColorText(agi::Color(0x11, 0x22, 0x33, 0x40)));
		Require(round_trip && round_trip->GetAssStyleFormatted() == agi::Color(0x11, 0x22, 0x33).GetAssStyleFormatted(),
				"The RGB-only colour entry did not preserve BGR order while separating alpha");
		auto const no_alpha = ParseColorText("&H332211&");
		Require(no_alpha && no_alpha->GetAssStyleFormatted() == agi::Color(0x11, 0x22, 0x33).GetAssStyleFormatted(),
				"The six-digit colour form did not read as opaque");
		Require(!ParseColorText("red") && !ParseColorText("&H12345&") && !ParseColorText("&H123456789&"),
				"The colour entry accepted a value it cannot name");
		SubtitleDocument document;
		document.Load("style-toggle.ass");
		document.SelectMouse(0);
		document.SetTextSelection({});
		auto const original = document.ActiveText();
		auto const seed = document.EffectiveColorAtCaret(ColorSlot::Primary);
		Require(seed && seed->GetAssStyleFormatted() == "&H00FFFFFF",
				"The colour seed did not read the event style's primary colour");

		Require(document.ApplyColorOverride(ColorSlot::Primary, agi::Color(0x11, 0x22, 0x33)),
				"A primary colour edit was ignored");
		std::string const colored = R"({\u1\c&H332211&}你好 🌏\N日本語, café)";
		Require(document.ActiveText() == colored, "The colour tag was not written at the caret");
		// The alpha byte is unchanged, so no alpha tag joins the block.
		Require(document.ActiveText().find("\\1a") == std::string::npos, "An unchanged alpha wrote an alpha tag");
		int const caret = static_cast<int>(colored.find("&H332211&")) + 9; // the value's own length
		RequireBookmark(document, {.insertion_point = caret, .selection_start = caret, .selection_end = caret});

		Require(document.ApplyColorOverride(ColorSlot::Primary, agi::Color(0x11, 0x22, 0x33, 0x40)),
				"A colour edit that only changes alpha was ignored");
		Require(document.ActiveText() == R"({\u1\c&H332211&\1a&H40&}你好 🌏\N日本語, café)",
				"The alpha tag was not written after the colour");

		Require(document.Undo() && document.ActiveText() == colored && document.Undo() && document.ActiveText() == original,
				"Colour edits did not undo back to the loaded row");

		// The font entry seeds from the face and size in effect at the caret and
		// writes only the part that differs, so a no-change selection gains no tags.
		// Undo restored an earlier bookmark, so address the row from its start.
		document.SetTextSelection({});
		auto const font_seed = document.EffectiveFontAtCaret();
		Require(font_seed && font_seed->first == "Arial" && font_seed->second == 24,
				"The font seed did not read the event style's face and size");
		Require(!document.ApplyFontOverride("Arial", 24) && document.ActiveText() == original,
				"A no-change font edit still wrote tags");
		Require(document.ApplyFontOverride("Arial", 30) && document.ActiveText() == R"({\u1\fs30}你好 🌏\N日本語, café)",
				"The font size was not written on its own");
		Require(document.ApplyFontOverride("Times New Roman", 30) &&
					document.ActiveText() == R"({\u1\fs30\fnTimes New Roman}你好 🌏\N日本語, café)",
				"The font face was not added beside the existing size");
		Require(document.Undo() && document.Undo() && document.ActiveText() == original,
				"Font edits did not undo back to the loaded row");

		std::array<std::string, 3> const font_originals = {
			R"({\u1}你😀A日本é🌏 tail)",
			"kept comment",
			R"({\fnNoto Sans}é🌏B日本é🌏 tail)"};
		std::array<std::string, 3> const font_changed = {
			R"({\u1}你😀A{\fnNoto Sans\fs31}日本é🌏 tail)",
			"kept comment",
			R"({\fnNoto Sans}é🌏B{\fs31}日本é🌏 tail)"};
		auto font_fixture = ReadBytes("style-toggle.ass");
		font_fixture.replace(font_fixture.find(original), original.size(), font_originals[0]);
		font_fixture.replace(font_fixture.find("Third row"), std::string("Third row").size(), font_originals[2]);
		font_fixture.insert(font_fixture.find("ScriptType:"), "Title: Font Unicode range\nUnknownField: retained font metadata\n");
		{
			std::ofstream out("font-unicode-range.ass", std::ios::binary);
			out << font_fixture;
			Require(static_cast<bool>(out), "Could not create the Unicode font range fixture");
		}
		document.Load("font-unicode-range.ass");
		document.SelectMouse(0);
		document.SelectMouse(2, {.ctrl = true});
		document.SelectMouse(0, {.alt = true});
		SubtitleTextSelection const font_before = {.insertion_point = 9, .selection_start = 9, .selection_end = 14};
		SubtitleTextSelection const font_after = {.insertion_point = 33, .selection_start = 28, .selection_end = 33};
		document.SetTextSelection(font_before);
		std::vector<AssDialogueBase> const font_rows(document.ReadOnlyFile()->Events.begin(), document.ReadOnlyFile()->Events.end());
		auto require_font_rows = [&](std::array<std::string, 3> const& text) {
			Require(document.RowCount() == 3 && document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>({0, 2}),
					"The multi-row font edit changed row count, active row, or selected rows");
			Require(document.ReadOnlyFile()->GetScriptInfo("Title") == "Font Unicode range" &&
						document.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained font metadata",
					"The multi-row font edit changed script metadata");
			std::size_t row = 0;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				AssDialogue expected(font_rows[row]);
				expected.Text = text[row];
				Require(line.Id == expected.Id,
						"The multi-row font edit changed row " + std::to_string(row) + " identity: actual=" +
							std::to_string(line.Id) + "; expected=" + std::to_string(expected.Id));
				Require(line.GetEntryData() == expected.GetEntryData(),
						"The multi-row font edit changed row " + std::to_string(row) + " raw text or event metadata: actual=" +
							line.GetEntryData() + "; expected=" + expected.GetEntryData());
				++row;
			}
			Require(ReadBytes("font-unicode-range.ass") == font_fixture, "The multi-row font edit implicitly saved the source");
		};
		require_font_rows(font_originals);
		RequireBookmark(document, font_before);
		Require(document.ApplyFontOverride("Noto Sans", 31), "The multi-row Unicode font edit was ignored");
		require_font_rows(font_changed);
		RequireBookmark(document, font_after);
		Require(document.Undo() && !document.CanUndo() && !document.IsModified(),
				"The multi-row font edit did not undo as one complete transaction");
		require_font_rows(font_originals);
		RequireBookmark(document, font_before);
		Require(document.Redo() && !document.CanRedo() && document.IsModified(),
				"The multi-row font edit did not redo as one complete transaction");
		require_font_rows(font_changed);
		RequireBookmark(document, font_after);
		Pass("ModelFontOverridePreservesMultiRowUnicodeRangeAndHistory");
		Pass("ModelColorOverrideWritesColorAlphaAndCaret");
	}

	static aegisub::gacui::AssSyntaxPalette SyntaxPalette() {
		aegisub::gacui::AssSyntaxPalette palette;
		palette.fill(Color(30, 30, 30));
		palette[agi::ass::SyntaxStyle::OVERRIDE] = Color(140, 60, 20);
		palette[agi::ass::SyntaxStyle::PUNCTUATION] = Color(128, 0, 128);
		palette[agi::ass::SyntaxStyle::TAG] = Color(0, 64, 220);
		palette[agi::ass::SyntaxStyle::PARAMETER] = Color(0, 120, 40);
		palette[agi::ass::SyntaxStyle::LINE_BREAK] = Color(170, 0, 0);
		palette[agi::ass::SyntaxStyle::DRAWING_CMD] = Color(200, 60, 0);
		palette[agi::ass::SyntaxStyle::DRAWING_X] = Color(20, 100, 180);
		palette[agi::ass::SyntaxStyle::DRAWING_Y] = Color(120, 40, 150);
		palette[agi::ass::SyntaxStyle::DRAWING_ENDPOINT_X] = Color(40, 100, 170);
		palette[agi::ass::SyntaxStyle::DRAWING_ENDPOINT_Y] = Color(130, 90, 10);
		palette[agi::ass::SyntaxStyle::ERROR] = Color(220, 0, 0);
		return palette;
	}

	static void ProjectAssSyntax(GuiDocumentViewer& viewer, aegisub::gacui::AssSyntaxPalette const& palette,
								 bool underline_endpoints, agi::SpellChecker *checker = nullptr,
								 aegisub::gacui::AssSyntaxEmphasis const& emphasis = {}) {
		aegisub::gacui::AssBodyAnalysis analysis;
		Require(analysis.Read(viewer), "Could not read the syntax fixture's native paragraphs");
		analysis.UpdateDiagnostics(checker);
		analysis.Project(viewer, palette, underline_endpoints, emphasis);
	}

	void AssSyntaxProjectionPreservesNativeHistoryAndUnicodeRanges() {
		{
			auto host = std::make_unique<GuiWindow>(theme::ThemeName::Window);
			host->SetClientSize(Size(900, 480));
			auto *isolated = new GuiMultilineTextBox(theme::ThemeName::MultilineTextBox);
			Require(host->AddChild(isolated), "Could not mount the native syntax/history editor");
			isolated->GetBoundsComposition()->SetAlignmentToParent(Margin(8, 8, 8, 8));
			host->ShowDeactivated();
			host->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*host);
			isolated->SetEditMode(GuiDocumentEditMode::Editable);
			isolated->LoadTextAndClearUndoRedo(L"seed");
			isolated->SetCaret(TextPos(0, 0), TextPos(0, 4));
			auto const source = ToGac("你😀é{\\b1}A\\N{\\p1}m 0 0\r\nl 40 20 m 0 0 l 40 20{\\p0}尾\r\n");
			isolated->SetSelectionText(source);
			isolated->SetCaret(TextPos(2, 0), TextPos(2, 0));
			isolated->SetSelectionText(L"!");
			Require(isolated->Undo() && isolated->GetText() == source && isolated->CanUndo() && isolated->CanRedo(),
					"The syntax fixture did not create independent native undo and redo entries");
			isolated->SetCaret(TextPos(1, 3), TextPos(0, 1));
			auto const begin = isolated->GetCaretBegin();
			auto const end = isolated->GetCaretEnd();
			int text_changes = 0;
			int history_changes = 0;
			auto text_event = isolated->TextChanged.AttachLambda([&](auto *, auto&) { ++text_changes; });
			auto history_event = isolated->UndoRedoChanged.AttachLambda([&](auto *, auto&) { ++history_changes; });
			auto detach_events = agi::make_scope_exit([&] { isolated->TextChanged.Detach(text_event); isolated->UndoRedoChanged.Detach(history_event); });
			auto palette = SyntaxPalette();
			ProjectAssSyntax(*isolated, palette, false);
			ProjectAssSyntax(*isolated, palette, false);
			Require(isolated->GetText() == source && isolated->GetCaretBegin() == begin && isolated->GetCaretEnd() == end,
					"Syntax projection changed Unicode text, paragraph breaks or reverse selection");
			Require(text_changes == 0 && history_changes == 0,
					"Syntax projection published a native text or history transaction");
			auto require_color = [&](TextPos first, TextPos last, Color expected) {
				auto style = isolated->GetDocument()->SummarizeStyle(first, last);
				Require(style && style->color && style->color.Value() == expected,
						"Syntax projection mapped an ASS token to the wrong UTF-16 range");
			};
			require_color(TextPos(0, 0), TextPos(0, 4), Color(30, 30, 30));
			require_color(TextPos(0, 4), TextPos(0, 5), Color(140, 60, 20));
			require_color(TextPos(0, 6), TextPos(0, 7), Color(0, 64, 220));
			require_color(TextPos(0, 7), TextPos(0, 8), Color(0, 120, 40));
			require_color(TextPos(0, 10), TextPos(0, 12), Color(170, 0, 0));
			require_color(TextPos(1, 0), TextPos(1, 1), Color(220, 0, 0));
			require_color(TextPos(1, 8), TextPos(1, 9), Color(200, 60, 0));
			require_color(TextPos(1, 14), TextPos(1, 15), Color(200, 60, 0));
			require_color(TextPos(1, 16), TextPos(1, 18), Color(20, 100, 180));
			require_color(TextPos(1, 19), TextPos(1, 21), Color(120, 40, 150));
			require_color(TextPos(1, 26), TextPos(1, 27), Color(30, 30, 30));
			Require(isolated->Redo() && isolated->GetText() == source + L"!" && !isolated->CanRedo(),
					"Syntax projection replaced or discarded the pre-existing native redo entry");
			Require(isolated->Undo() && isolated->GetText() == source && isolated->Undo() && isolated->GetText() == L"seed" && !isolated->CanUndo(),
					"Syntax projection inserted a hidden native undo step or corrupted the original edit");
			Require(isolated->Redo() && isolated->GetText() == source && isolated->Redo() && isolated->GetText() == source + L"!" && !isolated->CanRedo(),
					"Native redo did not replay the original text transactions after syntax projection");
			isolated->LoadTextAndClearUndoRedo(L"{\\p1}m 0 0 b 10 20 30 40 50 60{\\p0}");
			ProjectAssSyntax(*isolated, palette, false);
			require_color(TextPos(0, 13), TextPos(0, 15), Color(20, 100, 180));
			require_color(TextPos(0, 16), TextPos(0, 18), Color(120, 40, 150));
			require_color(TextPos(0, 19), TextPos(0, 21), Color(20, 100, 180));
			require_color(TextPos(0, 22), TextPos(0, 24), Color(120, 40, 150));
			require_color(TextPos(0, 25), TextPos(0, 27), Color(40, 100, 170));
			require_color(TextPos(0, 28), TextPos(0, 30), Color(130, 90, 10));
			std::string const endpoint_source = "你😀{\\p1}m 0 0 b 10 20 30 40 50 60{\\p0}尾";
			Require(endpoint_source.substr(32, 3) == "50 " && endpoint_source.substr(35, 2) == "60" && endpoint_source.substr(29, 2) == "40",
					"The independent endpoint byte oracle no longer describes its literal");
			isolated->LoadTextAndClearUndoRedo(L"seed");
			isolated->SetCaret(TextPos(0, 0), TextPos(0, 4));
			isolated->SetSelectionText(ToGac(endpoint_source));
			isolated->SetCaret(TextPos(0, isolated->GetText().Length()), TextPos(0, isolated->GetText().Length()));
			isolated->SetSelectionText(L"!");
			Require(isolated->Undo() && isolated->CanUndo() && isolated->CanRedo(), "Endpoint fixture did not establish both native histories");
			isolated->SetCaret(TextPos(0, 33), TextPos(0, 25));
			text_changes = history_changes = 0;
			ProjectAssSyntax(*isolated, palette, true);
			ProjectAssSyntax(*isolated, palette, true);
			for (auto const& range : {std::pair{28, 31}, std::pair{31, 33}}) {
				auto const style = isolated->GetDocument()->SummarizeStyle(TextPos(0, range.first), TextPos(0, range.second));
				Require(style && style->underline && style->underline.Value(), "Literal cubic endpoint range did not receive underline");
			}
			auto const control = isolated->GetDocument()->SummarizeStyle(TextPos(0, 25), TextPos(0, 27));
			Require(control && (!control->underline || !control->underline.Value()), "Endpoint underline leaked into the adjacent control-point Y");
			require_color(TextPos(0, 28), TextPos(0, 31), Color(40, 100, 170));
			require_color(TextPos(0, 31), TextPos(0, 33), Color(130, 90, 10));
			Require(FromGac(isolated->GetText()) == endpoint_source && isolated->GetCaretBegin() == TextPos(0, 33) && isolated->GetCaretEnd() == TextPos(0, 25) && text_changes == 0 && history_changes == 0,
					"Endpoint projection changed Unicode source, reverse selection or native events");
			Require(isolated->Redo() && FromGac(isolated->GetText()) == endpoint_source + "!" && isolated->Undo() && FromGac(isolated->GetText()) == endpoint_source && isolated->Undo() && isolated->GetText() == L"seed",
					"Endpoint projection inserted history or lost native Undo/Redo");
			auto const previous_locale = std::locale();
			auto restore_locale = agi::make_scope_exit([previous_locale] { std::locale::global(previous_locale); });
			std::locale::global(boost::locale::generator().generate(""));
			class EndpointSpellChecker final : public agi::SpellChecker {
				[[nodiscard]] bool IsAvailable() const override { return true; }
				void AddWord(std::string const&) override {}
				void RemoveWord(std::string const&) override {}
				bool CanAddWord(std::string const&) override { return false; }
				bool CanRemoveWord(std::string const&) override { return false; }
				bool CheckWord(std::string const& word) override { return word != "incorrect"; }
				std::vector<std::string> GetSuggestions(std::string const&) override { return {}; }
				std::vector<std::string> GetLanguageList() override { return {}; }
			} checker;
			isolated->LoadTextAndClearUndoRedo(ToGac(endpoint_source + " incorrect"));
			ProjectAssSyntax(*isolated, palette, false, &checker);
			auto spelling = isolated->GetDocument()->SummarizeStyle(TextPos(0, 40), TextPos(0, 49));
			auto endpoint = isolated->GetDocument()->SummarizeStyle(TextPos(0, 28), TextPos(0, 33));
			Require(spelling && spelling->underline && spelling->underline.Value() && endpoint && (!endpoint->underline || !endpoint->underline.Value()),
					"Disabled endpoint underline removed independent spelling underline or decorated an endpoint");
			ProjectAssSyntax(*isolated, palette, false);
			spelling = isolated->GetDocument()->SummarizeStyle(TextPos(0, 40), TextPos(0, 49));
			Require(spelling && (!spelling->underline || !spelling->underline.Value()), "The existing no-checker spelling gate retained old underline");
			isolated->LoadTextAndClearUndoRedo(L"");
			ProjectAssSyntax(*isolated, palette, false);
			Require(isolated->GetText() == L"" && !isolated->CanUndo() && !isolated->CanRedo() && isolated->GetCaretBegin() == TextPos(0, 0),
					"Syntax projection changed empty text or created history");
			isolated->LoadTextAndClearUndoRedo(source);
			ProjectAssSyntax(*isolated, palette, false);
			aegisub::gacui::smoke::CaptureWindow(*host, "ass-syntax-native-lifecycle.bmp");
		}
		Pass("AssSyntaxProjectionPreservesNativeHistoryAndUnicodeRanges");
	}

	std::vector<std::size_t> CapturedBodyColorMask(char const *path, Rect const& bounds, Color expected) {
		auto const first = window->GetNativeWindow()->Convert(bounds.LeftTop());
		auto const last = window->GetNativeWindow()->Convert(bounds.RightBottom());
		std::ifstream image(path, std::ios::binary);
		BITMAPFILEHEADER file{};
		BITMAPINFOHEADER info{};
		image.read(reinterpret_cast<char *>(&file), sizeof(file));
		image.read(reinterpret_cast<char *>(&info), sizeof(info));
		auto const native_size = window->GetNativeWindow()->GetClientSize();
		Require(image && file.bfType == 0x4D42 && info.biBitCount == 32 && info.biCompression == BI_RGB &&
					info.biWidth == native_size.x.value && -info.biHeight == native_size.y.value &&
					first.x.value >= 0 && first.y.value >= 0 && last.x.value <= info.biWidth && last.y.value <= -info.biHeight &&
					last.x.value > first.x.value && last.y.value > first.y.value,
				"Syntax pixel oracle requires the complete body in a top-down BGRA capture");
		std::vector<std::size_t> mask;
		std::vector<unsigned char> row(static_cast<std::size_t>(last.x.value - first.x.value) * 4);
		for (auto y = first.y.value; y < last.y.value; ++y) {
			auto const row_start = static_cast<std::size_t>(y) * static_cast<std::size_t>(info.biWidth);
			image.seekg(static_cast<std::streamoff>(file.bfOffBits + (row_start + static_cast<std::size_t>(first.x.value)) * 4));
			image.read(reinterpret_cast<char *>(row.data()), static_cast<std::streamsize>(row.size()));
			Require(static_cast<bool>(image), "Syntax capture ended before the native body pixels");
			for (std::size_t x = 0; x < row.size() / 4; ++x) {
				auto const at = x * 4;
				if (std::abs(static_cast<int>(row[at + 2]) - expected.r) <= 2 &&
					std::abs(static_cast<int>(row[at + 1]) - expected.g) <= 2 &&
					std::abs(static_cast<int>(row[at]) - expected.b) <= 2)
					mask.push_back(row_start + static_cast<std::size_t>(first.x.value) + x);
			}
		}
		return mask;
	}

	void AssSyntaxProjectionPreservesDocumentAndRendersColors() {
		OpenUnicodeOverrideFixture();
		auto *body = editor->GetTextEditor();
		auto const original = ui_document.ActiveText();
		body->SetCaret(TextPos(0, 0), TextPos(0, body->GetText().Length()));
		body->SetSelectionText(ToGac("你😀é{\\b1}A\\N{\\p1}m 0 0 l 40 20{\\p0}尾"));
		auto const text = body->GetText();
		auto const row = ui_document.ActiveRow();
		auto const revision = ui_document.Revision();
		auto const committed = ui_document.CommittedRevision();
		body->SetCaret(TextPos(0, 4), TextPos(0, 1));
		auto const bookmark = ui_document.TextSelection();
		auto palette = SyntaxPalette();
		aegisub::gacui::smoke::CaptureWindow(*window, "ass-syntax-plain.bmp");
		auto const body_bounds = body->GetBoundsComposition()->GetGlobalBounds();
		auto const tag_bounds = body->GetCaretBounds(TextPos(0, 6), true);
		ProjectAssSyntax(*body, palette, false);
		aegisub::gacui::smoke::CaptureWindow(*window, "ass-syntax-colors.bmp");
		palette[agi::ass::SyntaxStyle::TAG] = Color(210, 0, 130);
		ProjectAssSyntax(*body, palette, false);
		aegisub::gacui::smoke::CaptureWindow(*window, "ass-syntax-recolored.bmp");
		auto const plain_blue = CapturedBodyColorMask("ass-syntax-plain.bmp", body_bounds, Color(0, 64, 220));
		auto const plain_magenta = CapturedBodyColorMask("ass-syntax-plain.bmp", body_bounds, Color(210, 0, 130));
		auto const styled_blue = CapturedBodyColorMask("ass-syntax-colors.bmp", body_bounds, Color(0, 64, 220));
		auto const styled_magenta = CapturedBodyColorMask("ass-syntax-colors.bmp", body_bounds, Color(210, 0, 130));
		auto const recolored_blue = CapturedBodyColorMask("ass-syntax-recolored.bmp", body_bounds, Color(0, 64, 220));
		auto const recolored_magenta = CapturedBodyColorMask("ass-syntax-recolored.bmp", body_bounds, Color(210, 0, 130));
		std::ofstream("ass-syntax-pixels.tsv") << "phase\tblue-glyph-pixels\tmagenta-glyph-pixels\n"
											   << "plain\t" << plain_blue.size() << '\t' << plain_magenta.size() << '\n'
											   << "styled\t" << styled_blue.size() << '\t' << styled_magenta.size() << '\n'
											   << "recolored\t" << recolored_blue.size() << '\t' << recolored_magenta.size() << '\n';
		Require(plain_blue.empty() && plain_magenta.empty(), "Plain body unexpectedly contains syntax palette glyph colors");
		Require(styled_blue.size() >= 4 && styled_magenta.empty(),
				"ASS tag glyphs did not acquire the configured blue in native final pixels");
		Require(recolored_blue.empty() && recolored_magenta == styled_blue,
				"ASS tag glyph pixels did not change from blue to magenta at the same native positions");
		Require(body->GetBoundsComposition()->GetGlobalBounds() == body_bounds && body->GetCaretBounds(TextPos(0, 6), true) == tag_bounds,
				"Syntax color-only updates changed the body or ASS glyph geometry");
		Require(body->GetText() == text && ui_document.ActiveText() == FromGac(text) && ui_document.ActiveRow() == row &&
					ui_document.Revision() == revision && ui_document.CommittedRevision() == committed && ui_document.IsModified(),
				"Syntax-only recoloring changed document content, active row, revision or dirty state");
		RequireBookmark(ui_document, bookmark);
		Require(body->GetCaretBegin() == TextPos(0, 4) && body->GetCaretEnd() == TextPos(0, 1),
				"Syntax-only recoloring changed the native reverse selection");
		Require(!body->CanUndo() && !body->CanRedo(), "Syntax-only recoloring created body-local history");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == original && !ui_document.CanUndo() && !ui_document.IsModified(),
				"Syntax-only recoloring changed the document undo transaction or saved checkpoint");
		Click(EditorAction::Redo);
		Require(ui_document.ActiveText() == FromGac(text) && !ui_document.CanRedo() && ui_document.IsModified(),
				"Syntax-only recoloring changed the document redo transaction");
		Click(EditorAction::Undo);
		Pass("AssSyntaxProjectionPreservesDocumentAndRendersColors");
	}

	void BodyColorSwatchesRenderAndEditWithoutTextDecoration() {
		auto const show = OPT_GET("Subtitle/Highlight/Color Swatches")->GetBool();
		auto const click = OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool();
		auto restore_options = agi::make_scope_exit([&] {
			OPT_SET("Subtitle/Highlight/Color Swatches")->SetBool(show);
			OPT_SET("Subtitle/Highlight/Color Swatches Click to Edit")->SetBool(click);
		});
		OPT_SET("Subtitle/Highlight/Color Swatches")->SetBool(true);
		Require(!click, "The colour swatch click-to-edit default must remain disabled");
		WriteStyleOverrideFixture();
		std::string const first = "你😀{\\c&H0000FF&\\alpha&H80&}red{\\c&HFF0000&}blue";
		std::string const third = "你😀{\\c&H0000FF&\\alpha&H80&}other{\\c&HFF0000&}tail";
		std::string const suffix = R"({\t(0,100,\3c&H00FFFF&)\1a&H20&})";
		auto fixture = ReadBytes("style-toggle.ass");
		fixture.replace(fixture.find(R"({\u1}你好 🌏\N日本語, café)"), std::string_view(R"({\u1}你好 🌏\N日本語, café)").size(), first + suffix);
		fixture.replace(fixture.find("kept comment"), std::string_view("kept comment").size(), third);
		fixture.replace(fixture.find("Third row"), std::string_view("Third row").size(), third);
		{
			std::ofstream file("color-swatch.ass", std::ios::binary);
			file << fixture;
			Require(static_cast<bool>(file), "Could not write the colour swatch fixture");
		}
		Open("color-swatch.ass");
		PumpCompletion();
		for (auto const& selection : std::array{std::pair{0, 0}, std::pair{2, 1}, std::pair{0, 2}}) {
			GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
			click.left = true;
			click.itemIndex = selection.first;
			click.ctrl = selection.second == 1;
			click.alt = selection.second == 2;
			editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		}
		auto *body = editor->GetTextEditor();
		body->SetCaret(TextPos(0, 47), TextPos(0, 43));
		editor->GetActorEditor()->LoadTextAndClearUndoRedo(L"pending swatch actor");
		editor->GetEndEditor()->LoadTextAndClearUndoRedo(L"invalid swatch time");
		auto const source = ui_document.ReadOnlyFile();
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		std::vector<AssDialogueBase> const rows(source->Events.begin(), source->Events.end());
		auto current_rows = [&] {
			std::vector<std::string> result;
			for (auto const& row : ui_document.ReadOnlyFile()->Events) result.push_back(row.GetEntryData());
			return result;
		};
		auto const before_rows = current_rows();
		auto render = [&](char const *name) {
			DrainMainThreadQueue();
			aegisub::gacui::smoke::CaptureWindow(*window, std::string("color-swatch-prime-") + name + ".bmp");
			DrainMainThreadQueue();
			aegisub::gacui::smoke::CaptureWindow(*window, std::string("color-swatch-") + name + ".bmp");
			DrainMainThreadQueue();
		};
		render("initial");
		auto state = editor->GetBodyColorState();
		Require(state.enabled && state.layout_ready && state.source == source && state.revision == ui_document.Revision() &&
					state.line_id == ui_document.ActiveLine()->Id && state.source_text == first + suffix && state.swatches.size() == 2,
				"No live non-text colour swatches were published for the two plain RGB tokens");
		auto require_geometry = [&](auto const& observed) {
			auto *root = window->GetGraphicsHost()->GetMainComposition();
			auto const root_bounds = root->GetGlobalBounds();
			for (auto const& swatch : observed.swatches) {
				auto const area = swatch.bounds;
				Require(swatch.slot == 1 && area.Width() > 2 && area.Height() >= 3, "Colour swatch lost its visible RGB target allocation");
				auto const center = Point((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
				auto *hit = root->FindVisibleComposition(Point(center.x - root_bounds.x1, center.y - root_bounds.y1), true);
				Require(hit && hit->GetRelatedControl() == body, "Colour swatch is not the actual body-owned hit target");
				for (auto *ancestor = hit; ancestor; ancestor = ancestor->GetParent()) {
					auto const clip = ancestor->GetGlobalBounds();
					Require(area.x1 >= clip.x1 && area.x2 <= clip.x2 && area.y1 >= clip.y1 && area.y2 <= clip.y2,
							"Colour swatch is clipped by a live ancestor");
				}
				auto *native = window->GetNativeWindow();
				auto const start = native->Convert(area.LeftTop()), end = native->Convert(area.RightBottom());
				auto const client = native->GetClientSize();
				Require(start.x.value >= 0 && start.y.value >= 0 && end.x.value <= client.x.value && end.y.value <= client.y.value,
						"Colour swatch is outside its verified native client");
			}
		};
		require_geometry(state);
		auto const body_bounds = body->GetBoundsComposition()->GetGlobalBounds();
		Require(CapturedBodyColorMask("color-swatch-initial.bmp", body_bounds, Color(255, 0, 0)).size() >= 4 &&
					CapturedBodyColorMask("color-swatch-initial.bmp", body_bounds, Color(0, 0, 255)).size() >= 4,
				"Colour swatch RGB fills did not reach actual final pixels");
		Require(FromGac(body->GetText()) == first + suffix && current_rows() == before_rows && ui_document.Revision() == revision &&
					ui_document.CommittedRevision() == committed && !ui_document.IsModified() && !ui_document.CanUndo() && !body->CanUndo(),
				"Non-text swatch projection inserted text, changed rows or created history");
		RequireBookmark(ui_document, bookmark);
		Pass("BodyColorSwatchesRenderWithoutChangingSource");
		auto press_swatch = [&] {
			auto const current = editor->GetBodyColorState();
			Require(current.layout_ready && current.source == ui_document.ReadOnlyFile() && current.revision == ui_document.Revision() && current.line_id == ui_document.ActiveLine()->Id,
					"Colour input target was not rendered for the current owner and revision");
			require_geometry(current);
			auto red = std::ranges::find_if(current.swatches, [](auto const& value) { return value.color == agi::Color(255, 0, 0); });
			Require(red != current.swatches.end(), "The fresh red swatch target disappeared");
			auto const area = red->bounds;
			aegisub::gacui::smoke::OwnedKeyIo io(*window);
			io.Run(vl::WString(L"!LeftClick:") + vl::itow((area.x1 + area.x2) / 2) + L"," + vl::itow((area.y1 + area.y2) / 2));
			DrainMainThreadQueue();
		};
		auto click_swatch = [&] {
			press_swatch();
			auto *picker = editor->GetColorPickerDialog();
			Require(picker && picker->IsOpen() && picker->GetColor() == agi::Color(255, 0, 0, 0x80), "Colour swatch click did not open its token colour with effective alpha");
			return picker;
		};
		auto click_picker = [&](auto& picker, ColorPickerAction action, char const *capture_name = nullptr) {
			aegisub::gacui::smoke::CaptureWindow(*picker.GetWindow(), capture_name ? capture_name : action == ColorPickerAction::Cancel ? "color-swatch-picker-cancel.bmp"
																																		: "color-swatch-picker-accept.bmp");
			auto const area = picker.GetButton(action)->GetBoundsComposition()->GetGlobalBounds();
			aegisub::gacui::smoke::OwnedKeyIo io(*picker.GetWindow());
			io.Run(vl::WString(L"!LeftClick:") + vl::itow((area.x1 + area.x2) / 2) + L"," + vl::itow((area.y1 + area.y2) / 2));
			// Closing the shared modal posts WM_CLOSE; an IO queue barrier alone
			// cannot complete the native close and its document callback.
			auto const handle = windows::GetWindowsForm(picker.GetWindow()->GetNativeWindow())->GetWindowHandle();
			aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
			DWORD close_pid = 0;
			auto const close_thread = GetWindowThreadProcessId(handle, &close_pid);
			Require(IsWindow(handle) && close_pid == GetCurrentProcessId() && close_thread == GetCurrentThreadId() &&
						GetWindow(handle, GW_OWNER) == windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(),
					"Colour close target lost its verified process, thread or owner");
			MSG message{};
			int dispatched = 0;
			for (; dispatched < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++dispatched)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Owned swatch close exceeded its finite dispatch bound");
			DrainMainThreadQueue();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			DrainMainThreadQueue();
			std::ofstream close_trace("color-swatch-close.tsv", std::ios::app);
			close_trace << static_cast<int>(action) << '\t' << close_pid << '\t' << close_thread << '\t'
						<< reinterpret_cast<std::uintptr_t>(handle) << '\t' << dispatched << '\t' << picker.IsOpen() << '\t' << window->GetEnabled() << '\n';
			close_trace.flush();
			Require(static_cast<bool>(close_trace), "Could not retain the owned colour close receipt");
			Require(!picker.IsOpen() && window->GetEnabled(), "Colour swatch dialog did not complete its close callback");
		};
		press_swatch();
		Require(!editor->GetColorPickerDialog() || !editor->GetColorPickerDialog()->IsOpen(), "A default-disabled colour swatch opened the picker");
		body->SetCaret(TextPos(0, 47), TextPos(0, 43));
		Pass("BodyColorSwatchesDefaultRejectsClick");
		config::opt->Flush();
		auto const config_before = ReadBytes("syntax-workflow-config.json");
		int preferences_capture = 0;
		aegisub::gacui::PreferencesDialog *preferences = nullptr;
		GuiSelectableButton *toggle = nullptr;
		auto open_preferences = [&] {
			Require(editor->ExecuteCommand("app/options"), "Could not open Preferences through its editor command");
			preferences = editor->GetPreferencesDialog();
			Require(preferences && preferences->IsOpen() && !window->GetEnabled(), "Preferences did not acquire its modal editor owner");
			static_cast<aegisub::gacui::generated::PreferencesWindow *>(preferences->GetWindow())->SetSelectedPage(6);
			try {
				toggle = dynamic_cast<GuiSelectableButton *>(preferences->GetControl("colorSwatchesClickToEdit"));
			}
			catch (std::out_of_range const&) {
				throw std::runtime_error("Preferences is missing the colour swatch click-to-edit checkbox");
			}
			Require(toggle != nullptr, "Colour swatch preference is not a real selectable control");
			aegisub::gacui::smoke::CaptureWindow(*preferences->GetWindow(), "color-preferences-prime.bmp");
			auto *page = static_cast<GuiScrollContainer *>(preferences->GetControl("page:interface"));
			page->GetVerticalScroll()->SetPosition(toggle->GetBoundsComposition()->GetGlobalBounds().y1 - page->GetContainerComposition()->GetGlobalBounds().y1);
		};
		auto preference_click = [&](char const *name) {
			auto *modal = preferences->GetWindow();
			aegisub::gacui::smoke::CaptureWindow(*modal, "color-preferences-" + std::to_string(preferences_capture++) + ".bmp");
			auto *control = preferences->GetControl(name);
			auto const area = control->GetBoundsComposition()->GetGlobalBounds();
			Require(control->GetEnabled() && control->GetBoundsComposition()->GetEventuallyVisible() && area.Width() > 0 && area.Height() > 0,
					"Colour preference input target is not enabled and visible");
			for (GuiGraphicsComposition *ancestor = control->GetBoundsComposition(); ancestor; ancestor = ancestor->GetParent()) {
				auto const clip = ancestor->GetGlobalBounds();
				Require(area.x1 >= clip.x1 && area.x2 <= clip.x2 && area.y1 >= clip.y1 && area.y2 <= clip.y2, "Colour preference input target is clipped");
			}
			auto *native = modal->GetNativeWindow();
			auto const start = native->Convert(area.LeftTop()), end = native->Convert(area.RightBottom());
			auto const client = native->GetClientSize();
			Require(start.x.value >= 0 && start.y.value >= 0 && end.x.value <= client.x.value && end.y.value <= client.y.value, "Colour preference input target is outside its native client");
			auto const handle = windows::GetWindowsForm(native)->GetWindowHandle();
			DWORD pid = 0;
			Require(IsWindow(handle) && GetWindowThreadProcessId(handle, &pid) == GetCurrentThreadId() && pid == GetCurrentProcessId() &&
						GetWindow(handle, GW_OWNER) == windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(),
					"Colour preference target lost its actual native owner");
			aegisub::gacui::smoke::OwnedKeyIo io(*modal);
			io.Run(vl::WString(L"!LeftClick:") + vl::itow((area.x1 + area.x2) / 2) + L"," + vl::itow((area.y1 + area.y2) / 2));
			MSG message{};
			for (int dispatched = 0; dispatched < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++dispatched)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Preferences close exceeded its finite dispatch bound");
			DrainMainThreadQueue();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			DrainMainThreadQueue();
		};
		auto require_persisted = [&](bool expected) {
			auto defaults = ReadBytes("syntax-default-config.json");
			agi::Options reopened("syntax-workflow-config.json", {defaults.data(), defaults.size()}, agi::Options::FLUSH_SKIP);
			reopened.ConfigUser();
			Require(OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool() == expected && reopened.Get("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool() == expected,
					"Colour click preference differs between the live option and freshly loaded configuration");
		};
		open_preferences();
		Require(!toggle->GetSelected() && !preferences->GetControl("apply")->GetEnabled(), "Preferences did not load the unchanged disabled default");
		preference_click("colorSwatchesClickToEdit");
		Require(toggle->GetSelected() && preferences->GetControl("apply")->GetEnabled() && !OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool() && ReadBytes("syntax-workflow-config.json") == config_before,
				"A pending colour click toggle persisted before Apply");
		preference_click("cancel");
		Require(!preferences->IsOpen() && window->GetEnabled() && ReadBytes("syntax-workflow-config.json") == config_before, "Cancel saved the pending colour click preference");
		require_persisted(false);
		open_preferences();
		Require(!toggle->GetSelected(), "Preferences retained a cancelled colour click draft");
		preference_click("colorSwatchesClickToEdit");
		preference_click("apply");
		Require(preferences->IsOpen() && !preferences->GetControl("apply")->GetEnabled(), "Apply did not retain the modal with a clean baseline");
		require_persisted(true);
		auto const applied_config = ReadBytes("syntax-workflow-config.json");
		preference_click("colorSwatchesClickToEdit");
		preference_click("cancel");
		Require(!preferences->IsOpen() && window->GetEnabled() && ReadBytes("syntax-workflow-config.json") == applied_config, "Cancel reverted an already applied colour click preference");
		require_persisted(true);
		open_preferences();
		Require(toggle->GetSelected(), "Reopened Preferences lost its applied colour click value");
		preference_click("colorSwatchesClickToEdit");
		preference_click("accept");
		Require(!preferences->IsOpen() && window->GetEnabled() && ReadBytes("syntax-workflow-config.json") == config_before, "OK did not restore the exact disabled configuration");
		require_persisted(false);
		open_preferences();
		Require(!toggle->GetSelected(), "Reopened Preferences lost its accepted disabled value");
		preference_click("colorSwatchesClickToEdit");
		preference_click("accept");
		Require(!preferences->IsOpen() && window->GetEnabled(), "OK did not release its Preferences owner");
		require_persisted(true);
		Require(current_rows() == before_rows && ui_document.Revision() == revision && !ui_document.CanUndo() &&
					editor->GetActorEditor()->GetText() == L"pending swatch actor" && editor->GetEndEditor()->GetText() == L"invalid swatch time",
				"Preferences changed subtitle text, drafts or history");
		body->SetCaret(TextPos(0, 47), TextPos(0, 43));
		// Applied options retire swatch hit targets until the owning editor renders.
		render("preferences-applied");
		RequireBookmark(ui_document, bookmark);
		Pass("BodyColorSwatchPreferencesStageCancelApplyOkAndPersist");
		auto *picker = click_swatch();
		RequireBookmark(ui_document, bookmark);
		Require(body->GetCaretBegin() == TextPos(0, 47) && body->GetCaretEnd() == TextPos(0, 43), "Colour swatch press moved the stock body selection");
		click_picker(*picker, ColorPickerAction::Cancel);
		Require(current_rows() == before_rows && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed &&
					!ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() &&
					editor->GetActorEditor()->GetText() == L"pending swatch actor" && editor->GetEndEditor()->GetText() == L"invalid swatch time",
				"Cancelling a colour swatch changed document, alpha, drafts or history");
		RequireBookmark(ui_document, bookmark);
		Pass("BodyColorSwatchCancelPreservesBookmarkDraftsAndHistory");
		picker = click_swatch();
		picker->GetValueEditor()->SetFocused();
		aegisub::gacui::smoke::OwnedKeyIo picker_io(*picker->GetWindow());
		picker_io.Run(L"!KeyPress:Ctrl+A");
		picker_io.Run(L"!Type:&H00FF00&");
		Require(picker->GetColor() == agi::Color(0, 255, 0, 0x80), "RGB editing changed the swatch alpha before commit");
		click_picker(*picker, ColorPickerAction::Accept);
		std::size_t index = 0;
		for (auto const& row : ui_document.ReadOnlyFile()->Events) {
			AssDialogue expected(rows[index]);
			if (index == 0) expected.Text = "你😀{\\c&H00FF00&\\alpha&H80&}red{\\c&HFF0000&}blue" + suffix;
			if (index == 2) expected.Text = "你😀{\\c&H00FF00&\\alpha&H80&}other{\\c&HFF0000&}tail";
			Require(row.Id == expected.Id && row.GetEntryData() == expected.GetEntryData(), "Swatch commit changed another tag, alpha, selected row or event metadata");
			++index;
		}
		RequireBookmark(ui_document, {.insertion_point = 15, .selection_start = 15, .selection_end = 15});
		Require(ui_document.CanUndo() && !ui_document.CanRedo() && editor->GetActorEditor()->GetText() == L"pending swatch actor" &&
					editor->GetEndEditor()->GetText() == L"invalid swatch time" && ReadBytes("color-swatch.ass") == fixture,
				"Swatch commit lost unrelated drafts or implicitly saved the source");
		Click(EditorAction::Discard);
		Click(EditorAction::Undo);
		Require(current_rows() == before_rows && !ui_document.CanUndo() && !ui_document.IsModified(), "Swatch commit did not undo as one exact transaction");
		RequireBookmark(ui_document, bookmark);
		Click(EditorAction::Redo);
		Require(ui_document.ActiveText() == "你😀{\\c&H00FF00&\\alpha&H80&}red{\\c&HFF0000&}blue" + suffix && !ui_document.CanRedo(), "Swatch commit did not redo its exact text");
		Pass("BodyColorSwatchCommitPreservesAlphaAndOneHistoryStep");
		body->SetCaret(TextPos(0, 0), TextPos(0, body->GetText().Length()));
		std::string prefix;
		for (int word = 0; word < 720; ++word) prefix += "wrap ";
		std::string const wrapped = prefix + first + suffix;
		body->SetSelectionText(ToGac(wrapped));
		window->SetClientSize(Size(900, 600));
		window->ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		auto const target = static_cast<vl::vint>(prefix.size()) + 20;
		body->SetCaret(TextPos(0, target), TextPos(0, target));
		body->EnsureTextPositionVisible(TextPos(0, target), false);
		render("wrapped");
		state = editor->GetBodyColorState();
		Require(body->GetVerticalScroll()->GetPosition() > 0, "The wrapped colour fixture did not actually scroll");
		Require(state.layout_ready && state.source_text == wrapped && !state.swatches.empty() && FromGac(body->GetText()) == wrapped, "Wrapping/scrolling did not republish live swatch geometry");
		require_geometry(state);
		for (auto const& swatch : state.swatches)
			Require(CapturedBodyColorMask("color-swatch-wrapped.bmp", swatch.bounds, Color(swatch.color.r, swatch.color.g, swatch.color.b)).size() >= 4, "Scrolled swatch allocation did not match actual RGB pixels");
		editor->GetActorEditor()->LoadTextAndClearUndoRedo(L"pending scrolled swatch actor");
		editor->GetEndEditor()->LoadTextAndClearUndoRedo(L"invalid scrolled swatch time");
		auto const scrolled_rows = current_rows();
		auto const scrolled_revision = ui_document.Revision(), scrolled_committed = ui_document.CommittedRevision();
		auto const scrolled_bookmark = ui_document.TextSelection();
		auto const scrolled_anchor = body->GetCaretBegin(), scrolled_focus = body->GetCaretEnd();
		auto const scrolled_undo = ui_document.CanUndo(), scrolled_redo = ui_document.CanRedo();
		picker = click_swatch();
		RequireBookmark(ui_document, scrolled_bookmark);
		Require(body->GetCaretBegin() == scrolled_anchor && body->GetCaretEnd() == scrolled_focus, "Scrolled swatch press moved the text selection");
		click_picker(*picker, ColorPickerAction::Cancel, "color-swatch-picker-wrapped-cancel.bmp");
		Require(current_rows() == scrolled_rows && ui_document.Revision() == scrolled_revision && ui_document.CommittedRevision() == scrolled_committed &&
					ui_document.CanUndo() == scrolled_undo && ui_document.CanRedo() == scrolled_redo &&
					editor->GetActorEditor()->GetText() == L"pending scrolled swatch actor" && editor->GetEndEditor()->GetText() == L"invalid scrolled swatch time",
				"Cancelling the scrolled swatch changed text, history or unrelated drafts");
		RequireBookmark(ui_document, scrolled_bookmark);

		// Undo wrapping and recoloring, since each changed the selected third row.
		Click(EditorAction::Discard);
		Click(EditorAction::Undo);
		Click(EditorAction::Undo);
		Require(current_rows() == before_rows, "The same-text rebind requires the original identical bodies");
		Require(ui_document.ApplyVisualSelection({2}, 2), "Cannot select the first identical-text row");
		editor->RefreshAfterVideoAlignment(true);
		render("same-text-first");
		auto const first_row = editor->GetBodyColorState();
		Require(first_row.layout_ready && first_row.source_text == third && first_row.swatches.size() == 2,
				"The first identical-text row did not render its swatches");
		Require(ui_document.ApplyVisualSelection({1}, 1), "Cannot select the second identical-text row");
		editor->RefreshAfterVideoAlignment(true);
		Require(!editor->GetBodyColorState().layout_ready, "A same-text rebind retained the previous row's hit targets before rendering");
		render("same-text-second");
		auto const second_row = editor->GetBodyColorState();
		Require(second_row.layout_ready && second_row.source_text == third && second_row.swatches.size() == 2 &&
					second_row.line_id == ui_document.ActiveLine()->Id && first_row.line_id != second_row.line_id &&
					second_row.revision == ui_document.Revision(),
				"The same-text rebind did not publish swatches for the new active row");
		require_geometry(second_row);
		Pass("BodyColorSwatchesRecomputeWrappedAndScrolledGeometry");
	}

	void AssSyntaxBoldOptionsPreserveDraftsAndHistory() {
		OpenUnicodeOverrideFixture();
		auto *body = editor->GetTextEditor();
		std::string const literal = "你😀{\\clip(0,0,10,10)\\b1}Z";
		body->SetCaret(TextPos(0, 0), TextPos(0, body->GetText().Length()));
		body->SetSelectionText(ToGac(literal));
		body->SetCaret(TextPos(0, 24), TextPos(0, 4));
		editor->GetActorEditor()->LoadTextAndClearUndoRedo(L"pending appearance actor");
		editor->GetEndEditor()->LoadTextAndClearUndoRedo(L"invalid appearance time");
		auto const syntax = OPT_GET("Subtitle/Highlight/Syntax")->GetBool();
		auto const normal_bold = OPT_GET("Colour/Subtitle/Syntax/Bold/Normal")->GetBool();
		auto const tag_bold = OPT_GET("Colour/Subtitle/Syntax/Bold/Tags")->GetBool();
		auto restore = agi::make_scope_exit([&] {
			OPT_SET("Subtitle/Highlight/Syntax")->SetBool(syntax);
			OPT_SET("Colour/Subtitle/Syntax/Bold/Normal")->SetBool(normal_bold);
			OPT_SET("Colour/Subtitle/Syntax/Bold/Tags")->SetBool(tag_bold);
		});
		auto const source = ui_document.ReadOnlyFile();
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const bookmark = ui_document.TextSelection();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		auto const dirty = ui_document.IsModified(), undo = ui_document.CanUndo(), redo = ui_document.CanRedo();
		std::vector<std::string> rows;
		for (auto const& row : source->Events)
			rows.push_back(row.GetEntryData());
		int text_changes = 0, history_changes = 0;
		auto text_event = body->TextChanged.AttachLambda([&](auto *, auto&) { ++text_changes; });
		auto history_event = body->UndoRedoChanged.AttachLambda([&](auto *, auto&) { ++history_changes; });
		auto detach = agi::make_scope_exit([&] { body->TextChanged.Detach(text_event); body->UndoRedoChanged.Detach(history_event); });
		auto require_bold = [&](int begin, int end, bool expected) {
			auto const style = body->GetDocument()->SummarizeStyle(TextPos(0, begin), TextPos(0, end));
			Require(style && (style->bold && style->bold.Value()) == expected, "ASS bold option did not reach its independent literal token range");
		};
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
		OPT_SET("Colour/Subtitle/Syntax/Bold/Normal")->SetBool(false);
		OPT_SET("Colour/Subtitle/Syntax/Bold/Tags")->SetBool(true);
		require_bold(5, 9, true);
		require_bold(21, 22, true);
		require_bold(24, 25, false);
		aegisub::gacui::smoke::CaptureWindow(*window, "ass-appearance-bold.bmp");
		OPT_SET("Colour/Subtitle/Syntax/Bold/Tags")->SetBool(false);
		require_bold(5, 9, false);
		OPT_SET("Colour/Subtitle/Syntax/Bold/Normal")->SetBool(true);
		require_bold(5, 9, false);
		require_bold(24, 25, true);
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(false);
		require_bold(0, 25, true);
		OPT_SET("Colour/Subtitle/Syntax/Bold/Normal")->SetBool(false);
		require_bold(0, 25, false);
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
		OPT_SET("Colour/Subtitle/Syntax/Bold/Tags")->SetBool(true);
		require_bold(5, 9, true);
		std::vector<std::string> after;
		for (auto const& row : ui_document.ReadOnlyFile()->Events)
			after.push_back(row.GetEntryData());
		Require(ui_document.ReadOnlyFile() == source && after == rows && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed &&
					ui_document.ActiveRow() == active && ui_document.SelectedRows() == selected && ui_document.IsModified() == dirty && ui_document.CanUndo() == undo && ui_document.CanRedo() == redo,
				"ASS emphasis projection changed document identity, exact rows or global history");
		RequireBookmark(ui_document, bookmark);
		Require(FromGac(body->GetText()) == literal && body->GetCaretBegin() == TextPos(0, 24) && body->GetCaretEnd() == TextPos(0, 4) &&
					text_changes == 0 && history_changes == 0 && !body->CanUndo() && !body->CanRedo() &&
					editor->GetActorEditor()->GetText() == L"pending appearance actor" && editor->GetEndEditor()->GetText() == L"invalid appearance time" && editor->HasDraft(),
				"ASS emphasis projection changed text, reverse bookmark, native history or unrelated drafts");
		Pass("AssSyntaxBoldOptionsPreserveDraftsAndHistory");
	}

	void AssMatchedBracketsTrackCaretAndRebindWithoutHistory() {
		OpenUnicodeOverrideFixture();
		auto *body = editor->GetTextEditor();
		auto const original = ui_document.ActiveText();
		std::string const literal = "你😀{\\clip(0,0,10,10)\\b1}Z";
		body->SetCaret(TextPos(0, 0), TextPos(0, body->GetText().Length()));
		body->SetSelectionText(ToGac(literal));
		auto const syntax = OPT_GET("Subtitle/Highlight/Syntax")->GetBool();
		auto restore = agi::make_scope_exit([&] { OPT_SET("Subtitle/Highlight/Syntax")->SetBool(syntax); });
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
		auto const committed = ui_document.CommittedRevision();
		int text_changes = 0, history_changes = 0;
		auto text_event = body->TextChanged.AttachLambda([&](auto *, auto&) { ++text_changes; });
		auto history_event = body->UndoRedoChanged.AttachLambda([&](auto *, auto&) { ++history_changes; });
		auto detach = agi::make_scope_exit([&] { body->TextChanged.Detach(text_event); body->UndoRedoChanged.Detach(history_event); });
		std::ofstream receipt("ass-bracket-appearance.tsv");
		receipt << "caret\tcurly\tparentheses\ttext_changes\thistory_changes\n";
		for (auto const& state : std::array{std::pair{4, 1}, std::pair{10, 2}, std::pair{20, 2}, std::pair{24, 1}, std::pair{25, 0}}) {
			body->SetCaret(TextPos(0, state.first), TextPos(0, state.first));
			for (auto const& range : std::array{std::pair{3, 1}, std::pair{23, 1}, std::pair{9, 2}, std::pair{19, 2}, std::pair{24, 0}}) {
				auto const style = body->GetDocument()->SummarizeStyle(TextPos(0, range.first), TextPos(0, range.first + 1));
				bool const decorated = style && style->underline && style->underline.Value();
				Require(style && decorated == (range.second != 0 && range.second == state.second), "ASS bracket decoration did not track the actual caret or leaked into another token");
			}
			Require(FromGac(body->GetText()) == literal && ui_document.ActiveText() == literal && ui_document.CommittedRevision() == committed &&
						text_changes == 0 && history_changes == 0 && !body->CanUndo() && !body->CanRedo(),
					"Caret-only bracket projection wrote text or history");
			receipt << state.first << '\t' << (state.second == 1) << '\t' << (state.second == 2) << '\t' << text_changes << '\t' << history_changes << '\n';
		}
		auto const bracket_color = OPT_GET("Colour/Subtitle/Syntax/Brackets")->GetColor();
		auto const punctuation_color = OPT_GET("Colour/Subtitle/Syntax/Slashes")->GetColor();
		auto const background_color = OPT_GET("Colour/Subtitle/Background")->GetColor();
		auto restore_colors = agi::make_scope_exit([&] {
			OPT_SET("Colour/Subtitle/Syntax/Brackets")->SetColor(bracket_color);
			OPT_SET("Colour/Subtitle/Syntax/Slashes")->SetColor(punctuation_color);
			OPT_SET("Colour/Subtitle/Background")->SetColor(background_color);
		});
		std::vector<GuiGraphicsComposition *> documents;
		auto find_document = [&](auto const& self, GuiGraphicsComposition *node) -> void {
			if (node->GetOwnedElement().Cast<elements::GuiDocumentElement>()) documents.push_back(node);
			for (auto *child : node->Children()) self(self, child);
		};
		find_document(find_document, body->GetBoundsComposition());
		Require(documents.size() == 1, "Bracket pixels require exactly one native document composition");
		auto *native = window->GetNativeWindow();
		Require(native != nullptr, "Bracket pixels lost their native window");
		auto *screen = GetCurrentController()->ScreenService()->GetScreen(native);
		Require(screen && screen->GetScalingX() > 0 && screen->GetScalingY() > 0, "Bracket pixel evidence has no native screen scaling");
		std::ofstream pixels("ass-bracket-native-pixels.tsv");
		std::ofstream geometry("ass-bracket-native-geometry.tsv");
		geometry << "palette\tpair\tcolumn\tlogical_x1\tlogical_y1\tlogical_x2\tlogical_y2\tnative_x1\tnative_y1\tnative_x2\tnative_y2\n";
		Require(static_cast<bool>(geometry), "Cannot retain native bracket geometry");
		pixels << "palette\tpair\tadded_pixels\tfirst_bracket_pixels\tsecond_bracket_pixels\tnative_width\tnative_height\tscale_x\tscale_y\n";
		struct Palette {
			char const *name;
			agi::Color background, brackets;
		};
		for (auto const& palette : std::array{Palette{.name = "light", .background = agi::Color(250, 250, 250), .brackets = agi::Color(0, 80, 160)},
											  Palette{.name = "dark", .background = agi::Color(30, 30, 30), .brackets = agi::Color(0, 190, 230)}}) {
			OPT_SET("Colour/Subtitle/Background")->SetColor(palette.background);
			OPT_SET("Colour/Subtitle/Syntax/Brackets")->SetColor(palette.brackets);
			OPT_SET("Colour/Subtitle/Syntax/Slashes")->SetColor(palette.brackets);
			auto capture = [&](int caret, char const *phase) {
				body->SetCaret(TextPos(0, caret), TextPos(0, caret));
				auto const path = std::string("ass-appearance-") + palette.name + "-" + phase + ".bmp";
				aegisub::gacui::smoke::CaptureWindow(*window, path);
				Require(window->GetNativeWindow() == native, "Bracket capture changed native window identity");
				std::ifstream image(path, std::ios::binary);
				BITMAPFILEHEADER file{};
				BITMAPINFOHEADER info{};
				image.read(reinterpret_cast<char *>(&file), sizeof(file));
				image.read(reinterpret_cast<char *>(&info), sizeof(info));
				auto const client = native->GetClientSize();
				Require(image && file.bfType == 0x4D42 && info.biBitCount == 32 && info.biCompression == BI_RGB && info.biWidth == client.x.value && -info.biHeight == client.y.value, "Bracket pixels require the complete top-down native BGRA capture");
				std::vector<std::uint32_t> result(static_cast<std::size_t>(info.biWidth) * static_cast<std::size_t>(-info.biHeight));
				image.seekg(file.bfOffBits);
				image.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(result.size() * sizeof(std::uint32_t)));
				Require(static_cast<bool>(image), "Bracket capture ended before its native pixels");
				return result;
			};
			auto const baseline = capture(25, "unmatched");
			auto const unmatched_path = std::string("ass-appearance-") + palette.name + "-unmatched.bmp";
			Require(!CapturedBodyColorMask(unmatched_path.c_str(), body->GetBoundsComposition()->GetGlobalBounds(), Color(palette.brackets.r, palette.brackets.g, palette.brackets.b)).empty(), "Native unmatched bracket glyphs did not carry their configured color");
			auto const body_bounds = body->GetBoundsComposition()->GetGlobalBounds();
			auto const body_first = native->Convert(body_bounds.LeftTop()), body_last = native->Convert(body_bounds.RightBottom());
			auto const client = native->GetClientSize();
			auto distance_to_ink = [&](std::uint32_t pixel) {
				return std::abs(static_cast<int>((pixel >> 16) & 255) - palette.brackets.r) + std::abs(static_cast<int>((pixel >> 8) & 255) - palette.brackets.g) + std::abs(static_cast<int>(pixel & 255) - palette.brackets.b);
			};
			auto const document_bounds = documents.front()->GetGlobalBounds();
			auto character_bounds = [&](int column) {
				auto const first = body->GetCaretBounds(TextPos(0, column), false);
				auto const last = body->GetCaretBounds(TextPos(0, column + 1), true);
				Require(first.y1 == last.y1 && first.y2 == last.y2 && last.x1 > first.x1, "Native bracket glyph has no single-line allocation");
				return Rect(first.x1 + document_bounds.x1, first.y1 + document_bounds.y1, last.x1 + document_bounds.x1, first.y2 + document_bounds.y1);
			};
			for (auto const& pair : std::array{std::array{4, 3, 23}, std::array{10, 9, 19}}) {
				auto const bounds = std::array{character_bounds(pair[1]), character_bounds(pair[2])};
				for (std::size_t index = 0; index < bounds.size(); ++index) {
					auto const first = native->Convert(bounds[index].LeftTop()), last = native->Convert(bounds[index].RightBottom());
					geometry << palette.name << '\t' << pair[0] << '\t' << pair[index + 1] << '\t' << bounds[index].x1 << '\t' << bounds[index].y1 << '\t' << bounds[index].x2 << '\t' << bounds[index].y2 << '\t' << first.x.value << '\t' << first.y.value << '\t' << last.x.value << '\t' << last.y.value << '\n'
							 << std::flush;
				}
				Require(static_cast<bool>(geometry), "Cannot retain exact bracket glyph allocations");
				auto const marked = capture(pair[0], pair[0] == 4 ? "curly" : "parentheses");
				Require(marked.size() == baseline.size() && body->GetBoundsComposition()->GetGlobalBounds() == body_bounds && documents.front()->GetGlobalBounds() == document_bounds && character_bounds(pair[1]) == bounds[0] && character_bounds(pair[2]) == bounds[1], "Bracket emphasis changed the actual text allocation");
				std::vector<std::size_t> added;
				// Fractional-DPI DirectWrite underlines can be entirely antialiased.
				// Detect additional ink coverage, not only fully opaque palette pixels.
				for (auto y = body_first.y.value; y < body_last.y.value; ++y) {
					for (auto x = body_first.x.value; x < body_last.x.value; ++x) {
						auto const offset = static_cast<std::size_t>(y) * static_cast<std::size_t>(client.x.value) + static_cast<std::size_t>(x);
						if (distance_to_ink(marked[offset]) < distance_to_ink(baseline[offset])) added.push_back(offset);
					}
				}
				std::array<std::size_t, 2> counts{};
				for (auto const offset : added) {
					auto const x = static_cast<vl::vint>(offset % static_cast<std::size_t>(client.x.value));
					auto const y = static_cast<vl::vint>(offset / static_cast<std::size_t>(client.x.value));
					bool contained = false;
					for (std::size_t index = 0; index < bounds.size(); ++index) {
						// DirectWrite truncates caret x/top/height separately to logical
						// integers. Preserve the resulting intervals before scaling:
						// x loses <1 unit; top+height loses <2 units.
						Rect const coverage(static_cast<vl::vint>(std::floor(bounds[index].x1 * screen->GetScalingX())),
											static_cast<vl::vint>(std::floor(((bounds[index].y1 + bounds[index].y2) / 2.0) * screen->GetScalingY())),
											static_cast<vl::vint>(std::ceil((bounds[index].x2 + 1.0) * screen->GetScalingX())),
											static_cast<vl::vint>(std::ceil((bounds[index].y2 + 2.0) * screen->GetScalingY())));
						if (x >= coverage.x1 && x < coverage.x2 && y >= coverage.y1 && y < coverage.y2) {
							++counts[index];
							contained = true;
						}
					}
					if (!contained) {
						geometry << "outside\t" << pair[0] << '\t' << x << '\t' << y << '\n'
								 << std::flush;
					}
					Require(contained, "Native bracket emphasis painted outside the two public-caret quantization envelopes");
				}
				pixels << palette.name << '\t' << pair[0] << '\t' << added.size() << '\t' << counts[0] << '\t' << counts[1] << '\t' << client.x.value << '\t' << client.y.value << '\t' << screen->GetScalingX() << '\t' << screen->GetScalingY() << '\n'
					   << std::flush;
				Require(pixels && counts[0] >= 2 && counts[1] >= 2, "Both matched brackets did not acquire distinct native underline pixels");
			}
			auto const cleared = capture(25, "cleared");
			Require(cleared.size() == baseline.size() && body->GetBoundsComposition()->GetGlobalBounds() == body_bounds, "Clearing bracket emphasis changed the native allocation");
			for (auto y = body_first.y.value; y < body_last.y.value; ++y) {
				for (auto x = body_first.x.value; x < body_last.x.value; ++x) {
					auto const offset = static_cast<std::size_t>(y) * static_cast<std::size_t>(client.x.value) + static_cast<std::size_t>(x);
					Require((cleared[offset] & 0xFFFFFF) == (baseline[offset] & 0xFFFFFF), "Moving away from the pair left native underline pixels behind");
				}
			}
		}
		Require(FromGac(body->GetText()) == literal && ui_document.CommittedRevision() == committed && text_changes == 0 && history_changes == 0 && !body->CanUndo() && !body->CanRedo(), "Native bracket palette/caret checks changed text or history");
		body->SetCaret(TextPos(0, 4), TextPos(0, 4));
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(false);
		auto disabled = body->GetDocument()->SummarizeStyle(TextPos(0, 3), TextPos(0, 4));
		Require(disabled && (!disabled->underline || !disabled->underline.Value()), "Disabled syntax retained the matching bracket projection");
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
		receipt.flush();
		Require(static_cast<bool>(receipt), "Cannot retain bracket projection observations");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == original, "Caret projection inserted an extra global Undo step");
		Click(EditorAction::Redo);
		Require(ui_document.ActiveText() == literal, "Caret projection lost the exact global Redo text");
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.left = true;
		click.itemIndex = 1;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		auto plain = body->GetDocument()->SummarizeStyle(TextPos(0, 0), TextPos(0, body->GetText().Length()));
		Require(ui_document.ActiveRow() == 1 && FromGac(body->GetText()) == ui_document.ActiveText() && plain && (!plain->underline || !plain->underline.Value()),
				"Rebinding a plain row retained the old bracket projection");
		Pass("AssMatchedBracketsTrackCaretAndRebindWithoutHistory");
	}

	void AssEndpointOptionRefreshPreservesDraftsAndHistory() {
		Require(config::opt != nullptr, "Endpoint option test requires its configured host owner");
		OpenUnicodeOverrideFixture();
		auto *body = editor->GetTextEditor();
		std::string const literal = "你😀{\\p1}m 0 0 b 10 20 30 40 50 60{\\p0}尾";
		body->SetCaret(TextPos(0, 0), TextPos(0, body->GetText().Length()));
		body->SetSelectionText(ToGac(literal));
		auto events = [&] {
			std::vector<std::string> result;
			for (auto const& line : ui_document.ReadOnlyFile()->Events)
				result.push_back(line.GetEntryData());
			return result;
		};
		auto const before_numeric = events();
		auto *layer = editor->GetLayerEditor();
		PressArrow(layer, VKEY::KEY_UP);
		layer->LoadTextAndClearUndoRedo(L"+0042");
		layer->SetCaret(TextPos(0, 4), TextPos(0, 2));
		editor->GetMarginEditor(1)->LoadTextAndClearUndoRedo(L"-");
		editor->GetActorEditor()->LoadTextAndClearUndoRedo(L"pending actor");
		editor->GetEffectEditor()->LoadTextAndClearUndoRedo(L"pending effect");
		editor->GetEndEditor()->LoadTextAndClearUndoRedo(L"invalid time");
		body->SetCaret(TextPos(0, 33), TextPos(0, 25));
		auto const syntax_before = OPT_GET("Subtitle/Highlight/Syntax")->GetBool();
		auto const endpoint_before = OPT_GET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->GetBool();
		auto restore = agi::make_scope_exit([&] {
			OPT_SET("Subtitle/Highlight/Syntax")->SetBool(syntax_before);
			OPT_SET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->SetBool(endpoint_before);
		});
		auto const source = ui_document.ReadOnlyFile();
		auto const committed_events = events();
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		auto const selected = ui_document.SelectedRows();
		auto const active = ui_document.ActiveRow();
		auto const bookmark = ui_document.TextSelection();
		auto const modified = ui_document.IsModified(), can_undo = ui_document.CanUndo(), can_redo = ui_document.CanRedo();
		int text_changes = 0, history_changes = 0;
		auto text_event = body->TextChanged.AttachLambda([&](auto *, auto&) { ++text_changes; });
		auto history_event = body->UndoRedoChanged.AttachLambda([&](auto *, auto&) { ++history_changes; });
		auto detach = agi::make_scope_exit([&] { body->TextChanged.Detach(text_event); body->UndoRedoChanged.Detach(history_event); });
		int sequence = 0;
		for (auto const& state : {std::pair{true, true}, std::pair{true, false}, std::pair{false, true}, std::pair{false, false}, std::pair{true, false}, std::pair{true, true}}) {
			OPT_SET("Subtitle/Highlight/Syntax")->SetBool(state.first);
			OPT_SET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->SetBool(state.second);
			for (auto const& range : {std::pair{28, 31}, std::pair{31, 33}, std::pair{25, 27}}) {
				auto const style = body->GetDocument()->SummarizeStyle(TextPos(0, range.first), TextPos(0, range.second));
				bool const underlined = style && style->underline && style->underline.Value();
				Require(style && underlined == (range.first != 25 && state.first && state.second), "Endpoint option/syntax matrix differs at an independent literal UTF-16 range");
			}
			Require(source == ui_document.ReadOnlyFile() && events() == committed_events && ui_document.ActiveRow() == active && ui_document.SelectedRows() == selected && ui_document.Revision() == revision && ui_document.CommittedRevision() == committed && ui_document.IsModified() == modified && ui_document.CanUndo() == can_undo && ui_document.CanRedo() == can_redo,
					"A pure endpoint style transition changed the source, selected/active metadata or global history");
			Require(FromGac(body->GetText()) == literal && body->GetCaretBegin() == TextPos(0, 33) && body->GetCaretEnd() == TextPos(0, 25) && text_changes == 0 && history_changes == 0 && !body->CanUndo() && !body->CanRedo(),
					"An endpoint transition changed the body, reverse selection or native events/history");
			RequireBookmark(ui_document, bookmark);
			Require(ui_document.ActiveLine()->Layer == 42 && layer->GetText() == L"+0042" && layer->GetCaretBegin() == TextPos(0, 4) && layer->GetCaretEnd() == TextPos(0, 2) && editor->GetMarginEditor(1)->GetText() == L"-" && editor->GetActorEditor()->GetText() == L"pending actor" && editor->GetEffectEditor()->GetText() == L"pending effect" && editor->GetEndEditor()->GetText() == L"invalid time" && editor->HasDraft(),
					"An endpoint transition canonicalized committed raw numeric input or discarded another draft");
			if (sequence < 2)
				aegisub::gacui::smoke::CaptureWindow(*window, sequence == 0 ? "endpoint-on.bmp" : "endpoint-off.bmp");
			++sequence;
		}
		PressArrow(layer, VKEY::KEY_DOWN);
		Require(layer->GetText() == L"41" && !editor->HasDraft(), "Explicit endpoint fixture step did not finish drafts at its existing full-refresh boundary");
		auto const after_step = events();
		Click(EditorAction::Undo);
		Require(events() == before_numeric, "Endpoint style transitions changed the exact coalesced metadata Undo");
		Click(EditorAction::Redo);
		Require(events() == after_step, "Endpoint style transitions changed the exact metadata Redo");
		GuiItemMouseEventArgs click(editor->GetGrid()->GetBoundsComposition());
		click.left = true;
		click.itemIndex = 1;
		editor->GetGrid()->ItemLeftButtonDown.Execute(click);
		auto plain = body->GetDocument()->SummarizeStyle(TextPos(0, 0), TextPos(0, body->GetText().Length()));
		Require(plain && (!plain->underline || !plain->underline.Value()), "Rebinding a plain row retained an endpoint decoration");
		Require(ui_document.ActiveRow() == 1 && FromGac(body->GetText()) == ui_document.ActiveText(), "Plain-row input did not rebind the active source");
		GuiItemMouseEventArgs drawing_click(editor->GetGrid()->GetBoundsComposition());
		drawing_click.left = true;
		drawing_click.itemIndex = active;
		editor->GetGrid()->ItemLeftButtonDown.Execute(drawing_click);
		Require(ui_document.ActiveRow() == active && ui_document.ActiveText() == literal, "Drawing-row input did not rebind the active source");
		auto rebound = body->GetDocument()->SummarizeStyle(TextPos(0, 28), TextPos(0, 33));
		Require(FromGac(body->GetText()) == literal && rebound && rebound->underline && rebound->underline.Value(), "Rebinding the drawing row lost the enabled endpoint policy");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Pass("AssEndpointOptionRefreshPreservesDraftsAndHistory");
	}
	void WorkerChoiceFailuresAndQueuedCancellationSettleWithoutUi() {
		enum class Boundary : std::uint8_t { HandlerThrows,
											 OwnerExpires,
											 StopRequested,
											 StopThenHandlerThrows,
											 HandlerErrorBeforeStop };
		for (auto const boundary : {Boundary::HandlerThrows, Boundary::OwnerExpires, Boundary::StopRequested, Boundary::StopThenHandlerThrows, Boundary::HandlerErrorBeforeStop}) {
			auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			std::stop_source stop;
			auto lifetime = agi::ui::MakeLifetime();
			agi::SingleChoiceInteractionRequest request;
			request.request_id = "component.worker-choice";
			request.choices = {"First", "Second"};
			auto const expected_identity = std::make_shared<int const>(0);
			auto const expected_error = std::make_exception_ptr(WorkerChoiceFailure(expected_identity));
			std::promise<std::optional<int>> completed;
			auto completion = completed.get_future();
			int shown = 0;
			auto sink = aegisub::gacui::CreateWorkerSingleChoiceSink(stop.get_token(), lifetime, [&](auto const& actual, auto const& reply) {
				Require(std::this_thread::get_id() == gui_thread && actual.request_id == request.request_id && actual.choices == request.choices,
						"Worker choice bridge dispatched its owned request off the GUI thread or changed its content");
				++shown;
				if (boundary == Boundary::StopThenHandlerThrows) {
					stop.request_stop();
					Require(completion.wait_until(deadline) == std::future_status::ready,
							"Stopped worker did not retire before the owner handler's late failure");
				}
				if (boundary == Boundary::HandlerThrows || boundary == Boundary::HandlerErrorBeforeStop || boundary == Boundary::StopThenHandlerThrows)
					std::rethrow_exception(expected_error);
				reply(0);
			});
			std::jthread worker([&] {
				try {
					completed.set_value(sink->RequestSingleChoice(request));
				}
				catch (...) {
					completed.set_exception(std::current_exception());
				}
			});
			auto cleanup = agi::make_scope_exit([&] {
				if (!worker.joinable())
					return;
				stop.request_stop();
				if (completion.wait_until(deadline) != std::future_status::ready) {
					report << "FAIL Worker choice cleanup exceeded its total deadline\n"
						   << std::flush;
					std::terminate();
				}
				worker.join();
			});
			std::deque<agi::dispatch::Thunk> callbacks;
			{
				std::unique_lock lock(pending_mutex);
				Require(pending_cv.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Worker choice request was not queued before its total deadline");
				callbacks.swap(pending);
			}
			std::optional<int> answer;
			std::exception_ptr observed_error;
			auto finish = [&] {
				Require(completion.wait_until(deadline) == std::future_status::ready, "Worker choice did not settle before its total deadline");
				worker.join();
				try {
					answer = completion.get();
				}
				catch (...) {
					observed_error = std::current_exception();
				}
			};
			if (boundary == Boundary::StopRequested) {
				stop.request_stop();
				finish();
			}
			else if (boundary == Boundary::OwnerExpires)
				lifetime.reset();
			std::exception_ptr owner_error;
			try {
				for (auto& callback : callbacks)
					callback();
			}
			catch (...) {
				owner_error = std::current_exception();
			}
			if (boundary == Boundary::StopThenHandlerThrows) {
				Require(!owner_error, "Late worker-choice handler failure bypassed dispatcher error forwarding");
				std::deque<agi::dispatch::Thunk> forwarded;
				{
					std::unique_lock lock(pending_mutex);
					Require(pending_cv.wait_until(lock, deadline, [&] { return !pending.empty(); }),
							"Dispatcher did not forward the late worker-choice handler failure before its total deadline");
					forwarded.swap(pending);
				}
				int forwarded_errors = 0;
				for (auto& callback : forwarded) {
					try {
						callback();
					}
					catch (...) {
						++forwarded_errors;
						owner_error = std::current_exception();
					}
				}
				Require(forwarded_errors == 1, "Dispatcher did not surface exactly one late worker-choice handler failure");
				{
					std::scoped_lock lock(pending_mutex);
					Require(pending.empty(), "Late worker-choice failure left an unobserved dispatcher callback");
				}
			}
			if (boundary == Boundary::HandlerErrorBeforeStop)
				stop.request_stop();
			if (boundary != Boundary::StopRequested)
				finish();
			Require(std::chrono::steady_clock::now() <= deadline, "Worker choice boundary exceeded its total deadline");
			auto inspect_error = [&](std::exception_ptr const& error) -> std::pair<bool, std::string> {
				if (!error)
					return {false, "none"};
				try {
					std::rethrow_exception(error);
				}
				catch (WorkerChoiceFailure const& failure) {
					bool const same_identity = failure.identity == expected_identity;
					return {same_identity && std::string_view(failure.what()) == WorkerChoiceFailure::Message,
							std::string("WorkerChoiceFailure(message=") + failure.what() + ", token=" + (same_identity ? "original" : "different") + ")"};
				}
				catch (std::exception const& failure) {
					return {false, std::string("unexpected exception: ") + failure.what()};
				}
				catch (...) {
					return {false, "unexpected non-standard exception"};
				}
			};
			auto const [worker_matches, worker_description] = inspect_error(observed_error);
			auto const [owner_matches, owner_description] = inspect_error(owner_error);
			std::ostringstream diagnostic_stream;
			diagnostic_stream << ": shown=" << shown << ", worker=" << worker_description << ", owner=" << owner_description
							  << ", selected=" << (answer ? std::to_string(*answer) : "none");
			auto const diagnostics = diagnostic_stream.str();
			if (boundary == Boundary::StopThenHandlerThrows) {
				Require(shown == 1 && !answer && !observed_error && owner_matches,
						"A handler failure after the waiting worker cancelled was silently stored as an orphan reply" + diagnostics);
				Pass("WorkerChoiceLateHandlerFailureSurfacesAfterWorkerCancellation");
			}
			else if (boundary == Boundary::HandlerThrows || boundary == Boundary::HandlerErrorBeforeStop) {
				Require(shown == 1 && worker_matches && !answer && !owner_error, "Worker choice handler exception was swallowed, wrapped or replaced by a selection" + diagnostics);
				if (boundary == Boundary::HandlerThrows)
					Pass("WorkerChoiceHandlerFailureReturnsExactExceptionToWaitingWorker");
				else
					Pass("WorkerChoiceSettledHandlerErrorWinsOverLaterStop");
			}
			else {
				Require(shown == 0 && !answer && !observed_error && !owner_error, "Expired or stopped queued worker choice showed UI, selected a value or raised an unrelated error" + diagnostics);
				if (boundary == Boundary::OwnerExpires) {
					Require(!stop.stop_requested(), "Owner-expiration test relied on a stop request to release its worker");
					Pass("WorkerChoiceQueuedOwnerExpirationSettlesCancelWithoutStopOrUi");
				}
				else
					Pass("WorkerChoiceQueuedStopWakesWorkerAndSuppressesLaterUi");
			}
		}
	}

	void CharsetLoaderPromptUsesOwnedCompleteChoicesAndOneSelectedEncoding() {
		agi::Options options("charset-loader-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "charset-loader-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		auto const& supported = agi::charset::GetEncodingsList<std::vector<std::string>>();
		Require(!supported.empty() && supported.front() == "Local", "The supported charset provider lost its Local initial choice");
		std::array<std::optional<int>, 5> const selections{
			CharsetChoiceIndex("Western (Windows-1252)"), std::nullopt, -1, static_cast<int>(supported.size()), CharsetChoiceIndex("English (US-ASCII)")};
		for (std::size_t partition = 0; partition < selections.size() + 1; ++partition) {
			aegisub::gacui::SubtitleLoader intake;
			auto choice = std::make_shared<ScriptedFpsChoice>();
			choice->selection = partition < selections.size() ? selections[partition] : std::nullopt;
			std::optional<aegisub::gacui::SubtitleLoadResult> result;
			auto cleanup = agi::make_scope_exit([&] { intake.CancelAndWait(); });
			auto complete = [&](auto value) {
				Require(!result, "Explicit charset loader published duplicate completion");
				result = std::move(value);
			};
			auto factory = [choice](std::stop_token const&) { return choice; };
			bool const ordinary = partition == selections.size();
			if (ordinary)
				intake.Start("charset-intake/utf8-bom.srt", complete, {}, factory);
			else
				intake.Start("charset-intake/legacy-windows1252.ass", complete, {}, factory, {}, aegisub::gacui::SubtitleLoader::EncodingMode::Prompt);
			auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			while (!result) {
				std::deque<agi::dispatch::Thunk> callbacks;
				{
					std::unique_lock lock(pending_mutex);
					Require(pending_cv.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Explicit charset loader did not settle within its total deadline");
					callbacks.swap(pending);
				}
				for (auto& callback : callbacks)
					callback();
				Require(std::chrono::steady_clock::now() <= deadline, "Charset completion callbacks exceeded their total deadline");
			}
			Require(!intake.IsLoading(), "Charset result did not retire its loader ownership");
			if (ordinary) {
				Require(choice->requests.empty() && result->document && !result->error && !result->cancelled,
						"Format-default intake inherited the previous explicit encoding request or failed BOM detection");
				RequireCharsetSrt(*result->document->ReadOnlyFile());
				continue;
			}
			Require(choice->requests.size() == 1 && choice->requests.front().choices == supported && choice->requests.front().default_choice == 0 &&
						choice->requests.front().request_id == "charset_choice.detected_charsets",
					"Explicit charset loader omitted/reordered supported encodings, changed Local default/request identity or prompted twice");
			if (partition == 0) {
				Require(result->document && !result->error && !result->cancelled, "The selected explicit encoding did not produce a successful document");
				RequireCharsetAss(*result->document->ReadOnlyFile());
			}
			else if (partition < 4)
				Require(result->cancelled && !result->document && !result->error, "Null or invalid explicit charset selection became empty success or an unrelated load failure");
			else {
				Require(result->error && !result->cancelled && !result->document, "Wrong explicit ASCII encoding was adopted or confused with user cancellation");
				bool bad_input = false;
				try {
					std::rethrow_exception(result->error);
				}
				catch (agi::charset::BadInput const&) {
					bad_input = true;
				}
				Require(bad_input, "Wrong selected encoding did not preserve the strict conversion error type");
			}
		}
		aegisub::gacui::SubtitleLoader unsupported;
		auto choice = std::make_shared<ScriptedFpsChoice>();
		RequireFailure([&] {
			unsupported.Start("txt-ui.txt", [](auto const&) { throw std::runtime_error("Unsupported explicit charset load published a completion"); }, {}, [choice](std::stop_token const&) { return choice; }, {}, aegisub::gacui::SubtitleLoader::EncodingMode::Prompt);
		},
					   "Explicit charset loader accepted an unsupported format");
		Require(!unsupported.IsLoading() && choice->requests.empty(), "Unsupported explicit charset format started a worker or requested encoding");
		Pass("CharsetLoaderPromptPreservesCompleteChoicesCancellationErrorsAndFormatDefaultIsolation");
	}

	void CharsetSelectedTxtLoaderOwnsSeedAndRejectsInvalidSelectionContracts() {
		agi::Options options("charset-selected-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "charset-selected-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		AssStyleStorage catalog;
		catalog.LoadCatalog("CharsetSelectedTxt");
		catalog.clear();
		auto style = std::make_unique<AssStyle>();
		style->font = "Selected TXT Snapshot Sans";
		style->fontsize = 37;
		style->Margin = {13, 24, 35};
		style->UpdateData();
		catalog.push_back(std::move(style));
		catalog.Save();
		OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(false);
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(901);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(507);
		OPT_SET("Subtitle Format/TXT/Default Style Catalog")->SetString("CharsetSelectedTxt");
		OPT_SET("Tool/Import/Text/Actor Separator")->SetString("=");
		OPT_SET("Tool/Import/Text/Comment Starter")->SetString("!!");
		OPT_SET("Tool/Import/Text/Include Blank")->SetBool(true);
		auto const snapshot = CaptureTXTImportSettings();
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(1600);
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(900);
		OPT_SET("Subtitle Format/TXT/Default Style Catalog")->SetString("");
		catalog[0]->font = "Changed TXT Catalog Sans";
		catalog[0]->fontsize = 99;
		catalog[0]->UpdateData();
		catalog.Save();
		options.Flush();
		auto const config_bytes = ReadBytes("charset-selected-options.json");
		auto const source_bytes = ReadBytes("charset-intake/legacy-windows1252.txt");
		using Mode = aegisub::gacui::SubtitleLoader::EncodingMode;
		auto choice = std::make_shared<ScriptedFpsChoice>();
		auto load = [&](agi::fs::path const& path, Mode mode, aegisub::gacui::SubtitleImportSettings settings, std::string encoding) {
			aegisub::gacui::SubtitleLoader intake;
			std::optional<aegisub::gacui::SubtitleLoadResult> result;
			auto cleanup = agi::make_scope_exit([&] { intake.CancelAndWait(); });
			intake.Start(path, [&](auto value) { result = std::move(value); }, std::move(settings), [choice](std::stop_token const&) { return choice; }, {}, mode, std::move(encoding));
			auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			while (!result) {
				std::deque<agi::dispatch::Thunk> callbacks;
				{
					std::unique_lock lock(pending_mutex);
					Require(pending_cv.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Selected charset loader did not settle within its total deadline");
					callbacks.swap(pending);
				}
				for (auto& callback : callbacks) callback();
				Require(std::chrono::steady_clock::now() <= deadline, "Selected charset callbacks exceeded their total deadline");
			}
			Require(!intake.IsLoading() && result->document && !result->error && !result->cancelled && choice->requests.empty(),
					"Selected charset failed to load or requested a second encoding choice");
			return result->document;
		};
		auto first = load("charset-intake/legacy-windows1252.txt", Mode::Selected, {.text = snapshot}, "Western (Windows-1252)");
		Require(first->ApplyText("Independent selected TXT owner edit"), "Selected TXT owner rejected an owned edit");
		auto second = load("charset-intake/legacy-windows1252.txt", Mode::Selected, {.text = snapshot}, "Western (Windows-1252)");
		RequireExplicitCharsetTxtRows(*second->ReadOnlyFile());
		Require(second->ReadOnlyFile()->GetScriptInfo("PlayResX") == "901" && second->ReadOnlyFile()->GetScriptInfo("PlayResY") == "507" &&
					second->ReadOnlyFile()->Styles.size() == 1 && second->ReadOnlyFile()->Styles.front().font == "Selected TXT Snapshot Sans" &&
					second->ReadOnlyFile()->Styles.front().fontsize == 37 && second->ReadOnlyFile()->Styles.front().Margin == std::array<int, 3>{13, 24, 35} &&
					first->ActiveText() == "Independent selected TXT owner edit" && first->CanUndo() && !second->CanUndo() && !second->CanSave(),
				"Selected TXT worker re-read mutable resolution/catalog contents or aliased a prior imported owner");
		auto ordinary = load("charset-intake/utf8-bom.txt", Mode::FormatDefault, {}, {});
		RequireExplicitCharsetTxtRows(*ordinary->ReadOnlyFile());
		Require(ordinary->ReadOnlyFile()->GetScriptInfo("PlayResX") == "1600" && ordinary->ReadOnlyFile()->Styles.front().font == "Arial",
				"Format-default startup boundary inherited explicit charset or stale selected TXT seed");
		struct Invalid {
			Mode mode;
			std::string encoding;
			agi::fs::path path;
		};
		std::array<Invalid, 5> const invalid{{{.mode = Mode::FormatDefault, .encoding = "Western (Windows-1252)", .path = "charset-intake/source.ass"},
											  {.mode = Mode::Prompt, .encoding = "Western (Windows-1252)", .path = "charset-intake/source.ass"},
											  {.mode = Mode::Selected, .encoding = "", .path = "charset-intake/legacy-windows1252.txt"},
											  {.mode = Mode::Selected, .encoding = "Western (Windows-1252)", .path = "ttxt-ui-v10.ttxt"},
											  {.mode = static_cast<Mode>(255), .encoding = "", .path = "charset-intake/source.ass"}}};
		for (auto const& input : invalid) {
			aegisub::gacui::SubtitleLoader intake;
			RequireFailure([&] { intake.Start(input.path, [](auto const&) { throw std::runtime_error("Invalid selected charset contract published a completion"); }, {}, [choice](std::stop_token const&) { return choice; }, {}, input.mode, input.encoding); },
						   "Invalid mode/selected-string/path contract was accepted");
			Require(!intake.IsLoading() && choice->requests.empty(), "Invalid selected charset contract started work or requested UI");
		}
		options.Flush();
		Require(ReadBytes("charset-selected-options.json") == config_bytes && ReadBytes("charset-intake/legacy-windows1252.txt") == source_bytes,
				"Selected/default charset loading persisted a global encoding override or changed source bytes");
		Pass("CharsetSelectedTxtLoaderOwnsSeedRejectsInvalidContractsAndDoesNotLeakIntoStartupDefaults");
	}

	void CharsetChoiceDialogTranslatesPromptButPreservesEncodingLabels() {
		class SentinelTranslation final : public TranslationService {
			std::vector<std::string> const& encodings;

			public:
			explicit SentinelTranslation(std::vector<std::string> const& encodings) : encodings(encodings) {}
			[[nodiscard]] std::string Translate(std::string const& msgid) const override {
				if (msgid == "Choose character set")
					return "Sentinel charset title Ω";
				if (msgid == "Aegisub could not narrow down the character set to a single one.\nPlease pick one below:")
					return "Sentinel charset message 日本語\nSélectionnez un encodage";
				if (msgid == "Already localized title Ω" || msgid == "Already localized message 日本語")
					return "Already localized request must not be translated again";
				if (std::ranges::find(encodings, msgid) != encodings.end())
					return "Encoding label must not be translated: " + msgid;
				return msgid;
			}
			[[nodiscard]] std::string TranslatePlural(std::string const& singular, std::string const& plural, unsigned long count) const override {
				return count == 1 ? singular : plural;
			}
		};
		auto const& encodings = agi::charset::GetEncodingsList<std::vector<std::string>>();
		auto const request = aegisub::charset_choice::BuildRequest(encodings);
		SentinelTranslation translation(encodings);
		auto const *previous_override = TranslationContext::CurrentThreadServiceOverride();
		bool completed = false;
		auto count_labels = [](GuiControl *root, vl::WString const& text) {
			int matches = 0;
			std::vector<GuiControl *> pending{root};
			while (!pending.empty()) {
				auto *control = pending.back();
				pending.pop_back();
				if (auto *label = dynamic_cast<GuiLabel *>(control))
					matches += label->GetText() == text;
				for (vl::vint child = 0; child < control->GetChildrenCount(); ++child)
					pending.push_back(control->GetChild(child));
			}
			return matches;
		};
		{
			TranslationContextGuard guard(&translation);
			aegisub::gacui::SingleChoiceDialog dialog(request, [&](std::optional<int>) { completed = true; });
			Require(dialog.GetWindow()->GetText() == L"Sentinel charset title Ω", "Charset dialog displayed untranslated shared prompt title");
			Require(count_labels(dialog.GetWindow(), L"Sentinel charset message 日本語\nSélectionnez un encodage") == 1 &&
						count_labels(dialog.GetWindow(), ToGac(request.message)) == 0,
					"Charset dialog did not show exactly one translated message label instead of its raw msgid");
			Require(dialog.GetChoices()->GetItems().Count() == static_cast<vl::vint>(encodings.size()) && dialog.GetChoices()->GetSelectedItemIndex() == 0,
					"Localized charset dialog changed its full encoding inventory or Local default selection");
			for (std::size_t index = 0; index < encodings.size(); ++index)
				Require(dialog.GetChoices()->GetItems().Get(static_cast<vl::vint>(index))->GetText() == ToGac(encodings[index]),
						"Charset adapter translated an encoding data label instead of only UI message IDs");
			agi::SingleChoiceInteractionRequest const localized{
				.title = "Already localized title Ω",
				.message = "Already localized message 日本語",
				.choices = {"From video (20)"},
				.request_id = "subtitle_fps_choice.selection"};
			aegisub::gacui::SingleChoiceDialog other(localized, [&](std::optional<int>) { completed = true; });
			Require(other.GetWindow()->GetText() == L"Already localized title Ω" &&
						count_labels(other.GetWindow(), L"Already localized message 日本語") == 1 &&
						other.GetChoices()->GetItems().Count() == 1 && other.GetChoices()->GetItems().Get(0)->GetText() == L"From video (20)",
					"Charset localization changed an already localized non-charset request or formatted choice label");
		}
		Require(!completed && TranslationContext::CurrentThreadServiceOverride() == previous_override,
				"Unshown charset dialog completed a selection or leaked the temporary translation context");
		Pass("CharsetChoiceDialogTranslatesSharedPromptWithoutTranslatingEncodingLabels");
	}

	void MatroskaLoaderAcceptedExtractionCancellationNeverPublishes() {
		class EntryCancelFactory final : public agi::BackgroundRunnerFactory {
			class Runner final : public agi::BackgroundRunner {
				std::function<void()> entered;

				public:
				explicit Runner(std::function<void()> entered) : entered(std::move(entered)) {}
				void Run(std::function<void(agi::ProgressSink *)> task) override {
					entered();
					agi::InlineBackgroundRunnerFactory inline_factory;
					inline_factory.Create({}, {})->Run(std::move(task));
				}
			};

			public:
			std::function<void()> entered;
			int created = 0;
			std::unique_ptr<agi::BackgroundRunner> Create(std::string const& title, std::string const& message) override {
				Require(!title.empty() && !message.empty(), "Matroska extraction discarded its progress request metadata");
				++created;
				return std::make_unique<Runner>(entered);
			}
		};
		agi::Options options("matroska-loader-options.json", {reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		paths.SetToken("?user", std::filesystem::current_path() / "matroska-loader-profile");
		auto *previous_options = std::exchange(config::opt, &options);
		auto *previous_paths = std::exchange(config::path, &paths);
		auto restore = agi::make_scope_exit([&] { config::opt = previous_options; config::path = previous_paths; });
		aegisub::gacui::SubtitleLoader intake;
		auto lifetime = agi::ui::MakeLifetime();
		auto inner = std::make_shared<EntryCancelFactory>();
		bool entered = false;
		inner->entered = [&] {
			Require(std::this_thread::get_id() == gui_thread && intake.IsLoading(), "Matroska runner entry did not belong to an accepted active owner task");
			entered = true;
			intake.Cancel();
		};
		std::optional<aegisub::gacui::SubtitleLoadResult> result;
		auto cleanup = agi::make_scope_exit([&] { intake.CancelAndWait(); });
		auto const bytes = ReadBytes("subtitle-intake/single-utf8.mks");
		intake.Start("subtitle-intake/single-utf8.mks", [&](auto value) {
			Require(!result, "Cancelled Matroska loader published more than one completion");
			result = std::move(value); }, {}, {}, [inner, lifetime](std::stop_token stop) { return aegisub::gacui::CreateWorkerBackgroundRunnerFactory(inner, std::move(stop), lifetime); });
		auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (!result) {
			std::deque<agi::dispatch::Thunk> callbacks;
			{
				std::unique_lock lock(pending_mutex);
				Require(pending_cv.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Accepted Matroska extraction did not settle before its total deadline");
				callbacks.swap(pending);
			}
			for (auto& callback : callbacks)
				callback();
			Require(std::chrono::steady_clock::now() <= deadline, "Matroska extraction cancellation exceeded its total deadline");
		}
		Require(entered && inner->created == 1 && result->cancelled && !result->document && !result->error && !intake.IsLoading() &&
					ReadBytes("subtitle-intake/single-utf8.mks") == bytes,
				"Stopping an accepted Matroska extraction published an empty/result owner, raised an unrelated error or changed its source");
		Pass("MatroskaLoaderAcceptedExtractionEntryCancelSettlesWithoutDocumentPublication");
	}

	GuiDocumentViewer *workspace_lua = nullptr;
	GuiControl *workspace_ass_host = nullptr;
	GuiControl *workspace_lua_host = nullptr;

	void ShowWorkspaceEditor(bool use_lua) {
		workspace_ass_host->SetVisible(!use_lua);
		workspace_lua_host->SetVisible(use_lua);
	}

	void WorkspaceTabReceipt(char const *phase, vl::WString const& expected_body) {
		auto *body = editor->GetTextEditor();
		auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
		auto *focused_control = focused ? focused->GetRelatedControl() : nullptr;
		auto *active = editor->GetActiveTextEditor();
		auto role = [&](GuiControl *control) {
			if (!control) return "none";
			if (control == body) return "ass";
			if (control == workspace_lua) return "fixture-multiline";
			if (control == workspace_lua_host) return "fixture-owner";
			if (control == workspace_ass_host) return "ass-owner";
			if (control == window.get()) return "window";
			return "other";
		};
		std::ofstream state("workspace-tab-state.tsv", std::ios::app);
		state << phase << '\t' << WrapUtf16(expected_body) << '\t' << WrapUtf16(body->GetText()) << '\t' << WrapUtf16(ToGac(ui_document.ActiveText()))
			  << '\t' << (body->GetText() == expected_body) << '\t' << ui_document.IsModified() << '\t' << ui_document.Revision() << '\t' << ui_document.CommittedRevision()
			  << '\t' << reinterpret_cast<std::uintptr_t>(focused) << '\t' << reinterpret_cast<std::uintptr_t>(focused_control) << '\t' << role(focused_control)
			  << '\t' << reinterpret_cast<std::uintptr_t>(active) << '\t' << role(active) << '\t' << (active != body)
			  << '\t' << reinterpret_cast<std::uintptr_t>(body->GetFocusableComposition()) << '\t' << reinterpret_cast<std::uintptr_t>(workspace_lua->GetFocusableComposition())
			  << '\t' << workspace_ass_host->GetVisible() << '\t' << workspace_lua_host->GetVisible() << '\t' << workspace_lua->GetFocusableComposition()->GetEventuallyVisible()
			  << '\t' << WrapUtf16(workspace_lua->GetText()) << '\n';
		Require(static_cast<bool>(state), "Could not retain independent ASS Tab input state");
		std::ofstream controls("workspace-tab-controls.tsv", std::ios::app);
		std::size_t order = 0;
		std::function<void(GuiControl *, std::string const&)> visit = [&](GuiControl *control, std::string const& path) {
			auto *action = control->QueryTypedService<IGuiTabAction>();
			auto *focusable = control->GetFocusableComposition();
			controls << phase << "\tpublic-control-tree-preorder-not-manager-cache\t" << order++ << '\t' << path
					 << '\t' << reinterpret_cast<std::uintptr_t>(control) << '\t' << role(control) << '\t' << reinterpret_cast<std::uintptr_t>(control->GetParent())
					 << '\t' << WrapUtf16(control->GetText()) << '\t' << (action != nullptr) << '\t' << (action ? std::to_string(action->GetTabPriority()) : "absent")
					 << '\t' << (action && action->IsTabAvailable()) << '\t' << (action && action->IsTabEnabled()) << '\t' << (action && action->GetAcceptTabInput())
					 << '\t' << control->GetVisible() << '\t' << control->GetEnabled() << '\t' << reinterpret_cast<std::uintptr_t>(focusable)
					 << '\t' << (focusable && focusable->GetEventuallyVisible()) << '\n';
			for (vl::vint i = 0; i < control->GetChildrenCount(); ++i)
				visit(control->GetChild(i), path + "." + std::to_string(i));
		};
		visit(window.get(), "0");
		Require(static_cast<bool>(controls), "Could not retain public control-tree Tab candidate inventory");
	}

	void RequireSyntaxColor(GuiDocumentViewer& control, TextPos begin, TextPos end, Color expected) {
		auto style = control.GetDocument()->SummarizeStyle(begin, end);
		Require(style && style->color && style->color.Value() == expected, "Product syntax foreground differs at the declared UTF-16 token range");
	}

	void IntegratedAssViewerSyntaxDraftAndSelectionNavigation() {
		auto *body = editor->GetTextEditor();
		auto const source = ui_document.ActiveText();
		auto const bytes = ReadBytes("syntax-workflow.ass");
		auto const lua_text = workspace_lua->GetText();
		auto const revision = ui_document.Revision(), committed = ui_document.CommittedRevision();
		Require(body->GetDocument()->paragraphs.Count() == 1 && !ui_document.CanUndo() && !ui_document.CanRedo() && !ui_document.IsModified() && !body->CanUndo() && !body->CanRedo(), "Integrated ASS viewer did not begin with its clean global history owner");
		auto const tags = OPT_GET("Colour/Subtitle/Syntax/Tags")->GetColor();
		RequireSyntaxColor(*body, TextPos(0, 2), TextPos(0, 3), Color(tags.r, tags.g, tags.b));
		body->SetCaret(TextPos(0, 7), TextPos(0, 5));
		auto const bookmark = ui_document.TextSelection();
		auto const model = body->GetDocument();
		OPT_SET("Colour/Subtitle/Syntax/Tags")->SetColor(agi::Color(210, 0, 130));
		RequireSyntaxColor(*body, TextPos(0, 2), TextPos(0, 3), Color(210, 0, 130));
		Require(ui_document.Revision() == revision && ui_document.CommittedRevision() == committed && ui_document.ActiveText() == source && body->GetDocument() == model && body->GetCaretBegin() == TextPos(0, 7) && body->GetCaretEnd() == TextPos(0, 5) && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !body->CanUndo() && !body->CanRedo(), "Integrated syntax projection changed source, selection, model or history");
		RequireBookmark(ui_document, bookmark);
		OPT_SET("Colour/Subtitle/Syntax/Tags")->SetColor(tags);
		GuiItemMouseEventArgs selection(editor->GetGrid()->GetBoundsComposition());
		selection.left = true;
		selection.itemIndex = 1;
		editor->GetGrid()->ItemLeftButtonDown.Execute(selection);
		Require(ui_document.ActiveRow() == 1 && ui_document.SelectedRows() == std::vector<int>{1} && ui_document.CanNavigateSelectionBack() && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo(), "Integrated viewer changed independent row-selection history ownership");
		auto const selected_revision = ui_document.Revision();
		auto const selected_source = ui_document.ActiveText();
		editor->GetStartEditor()->SetText(L"invalid pending timing");
		auto const blocked_navigation = editor->QueryCommand("grid/selection/back");
		Require(editor->HasDraft() && blocked_navigation.exists && !blocked_navigation.enabled && editor->ExecuteCommand("grid/selection/back"), "Integrated viewer bypassed the pending timing draft navigation gate");
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Open("syntax-workflow.ass");
		Require(!loader.IsLoading() && editor->HasDraft() && ui_document.Revision() == selected_revision && ui_document.CommittedRevision() == committed && ui_document.ActiveRow() == 1 && ui_document.SelectedRows() == std::vector<int>{1} && ui_document.ActiveText() == selected_source && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && editor->GetStartEditor()->GetText() == L"invalid pending timing" && ReadBytes("syntax-workflow.ass") == bytes && workspace_lua->GetText() == lua_text && dialogs->decisions.empty(), "Cancelled integrated Open changed the draft, selected owner, source, history or fixture viewer");
		editor->DiscardDraft();
		auto const ready_navigation = editor->QueryCommand("grid/selection/back");
		Require(!editor->HasDraft() && ready_navigation.exists && ready_navigation.enabled && editor->ExecuteCommand("grid/selection/back") && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{0} && ui_document.ActiveText() == source && ui_document.CommittedRevision() == committed && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo(), "Integrated viewer failed to restore independent selection navigation without content history");
		RequireBookmark(ui_document, {});
		Require(body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, 0) && workspace_lua->GetText() == lua_text && ReadBytes("syntax-workflow.ass") == bytes, "Integrated navigation did not reset the changed-row caret or changed the scratch owner/source bytes");
		Pass("IntegratedAssViewerSyntaxDraftAndSelectionNavigation");
	}
	void SyntaxRecord(char const *phase, GuiDocumentViewer& control) {
		std::ofstream text(std::string("syntax-") + phase + ".txt", std::ios::binary);
		text << FromGac(control.GetText());
		Require(static_cast<bool>(text), "Could not retain an exact workflow text snapshot");
		auto a = control.GetCaretBegin(), b = control.GetCaretEnd();
		std::ofstream state("syntax-workflow-state.tsv", std::ios::app);
		state << phase << '	' << control.GetText().Length() << '	' << a.row << '	' << a.column << '	' << b.row << '	' << b.column
			  << '	' << control.CanUndo() << '	' << control.CanRedo() << '	' << control.GetModified() << '	' << ui_document.Revision()
			  << '	' << ui_document.CommittedRevision() << '	' << ui_document.IsModified() << '	' << ui_document.CanUndo() << '	' << ui_document.CanRedo() << '\n';
		Require(static_cast<bool>(state), "Could not retain workflow state");
	}

	struct WorkspaceWrapAllocation {
		Size client;
		Rect body, document, clip;
		std::string raw;
	};
	struct WorkspaceWrapState {
		EditorSmoke *owner = nullptr;
		GuiDocumentViewer *body = nullptr, *lua = nullptr;
		GuiGraphicsComposition *document = nullptr;
		INativeWindow *native = nullptr;
		vl::Ptr<DocumentModel> ass_model, lua_model;
		std::string baseline_owner;
		std::array<WorkspaceWrapAllocation, 3> allocations;
		std::array<Rect, 3> carets;
		std::chrono::steady_clock::time_point started, deadline;
		std::function<void()> finish;
		vl::Ptr<INativeDelay> watchdog;
		vl::Ptr<IGuiGraphicsEventHandler> closing, destroying;
		int stage = 0, phase = 0, sequence = 0, render_requests = 0, queries = 0;
		bool canceled = false;
	};
	std::shared_ptr<WorkspaceWrapState> workspace_wrap;

	static std::string WrapUtf16(vl::WString const& text) {
		constexpr char digits[] = "0123456789ABCDEF";
		std::string result;
		for (vl::vint i = 0; i < text.Length(); ++i) {
			auto unit = static_cast<unsigned int>(text[i]);
			if (i) result += ' ';
			for (int shift = 12; shift >= 0; shift -= 4) result += digits[(unit >> shift) & 15];
		}
		return result;
	}
	std::string WorkspaceWrapOwner(WorkspaceWrapState const& state) {
		std::ostringstream out;
		auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
		out << "active_editor_is_ass\t" << (editor->GetActiveTextEditor() == state.body) << "\nactive_editor_is_lua\t" << (editor->GetActiveTextEditor() == state.lua) << "\nlogical_focus_is_ass\t" << (focused == state.body->GetFocusableComposition()) << "\nlogical_focus_is_lua\t" << (focused == state.lua->GetFocusableComposition()) << '\n';
		out << "ass_source_utf16_hex\t" << WrapUtf16(ToGac(ui_document.ActiveText())) << "\nactive_row\t" << ui_document.ActiveRow()
			<< "\nrevision\t" << ui_document.Revision() << "\ncommitted_revision\t" << ui_document.CommittedRevision()
			<< "\ndomain_dirty\t" << ui_document.IsModified() << "\nglobal_undo\t" << ui_document.CanUndo() << "\nglobal_redo\t" << ui_document.CanRedo();
		auto bookmark = ui_document.TextSelection();
		out << "\nbookmark\t" << bookmark.insertion_point << '\t' << bookmark.selection_start << '\t' << bookmark.selection_end;
		for (bool ass : {true, false}) {
			auto *control = ass ? state.body : state.lua;
			auto a = control->GetCaretBegin(), b = control->GetCaretEnd();
			out << '\n'
				<< (ass ? "ass" : "lua") << "_owner\t" << (control->GetDocument() == (ass ? state.ass_model : state.lua_model))
				<< '\t' << control->GetDocument()->paragraphs.Count() << '\t' << a.row << '\t' << a.column << '\t' << b.row << '\t' << b.column
				<< '\t' << control->CanUndo() << '\t' << control->CanRedo() << '\t' << control->GetModified()
				<< '\n'
				<< (ass ? "ass" : "lua") << "_text_utf16_hex\t" << WrapUtf16(control->GetText());
		}
		out << '\n';
		return out.str();
	}
	WorkspaceWrapAllocation WorkspaceWrapLayout(WorkspaceWrapState const& state) {
		Require(window->GetNativeWindow() == state.native, "Soft-wrap native window changed");
		WorkspaceWrapAllocation result;
		result.client = window->GetClientSize();
		result.body = state.body->GetBoundsComposition()->GetGlobalBounds();
		result.document = state.document->GetGlobalBounds();
		result.clip = Rect(Point(0, 0), result.client);
		std::ostringstream out;
		auto rect = [&](char const *name, Rect value) { out << name << '\t' << value.x1 << '\t' << value.y1 << '\t' << value.x2 << '\t' << value.y2 << '\n'; };
		auto native_size = state.native->GetClientSize();
		auto native_bounds = state.native->GetClientBoundsInScreen();
		out << "logical_client\t" << result.client.x << '\t' << result.client.y << "\nnative_client_size\t" << native_size.x.value << '\t' << native_size.y.value
			<< "\nnative_client_screen\t" << native_bounds.x1.value << '\t' << native_bounds.y1.value << '\t' << native_bounds.x2.value << '\t' << native_bounds.y2.value << '\n';
		auto *screen = GetCurrentController()->ScreenService()->GetScreen(state.native);
		out << "screen_scale_present\t" << (screen != nullptr) << '\n';
		if (screen) out << "screen_scale\t" << screen->GetScalingX() << '\t' << screen->GetScalingY() << '\n';
		rect("body_bounds", result.body);
		rect("body_client", state.body->GetBoundsComposition()->GetCachedClientArea());
		rect("document_bounds", result.document);
		rect("document_client", state.document->GetCachedClientArea());
		rect("view_bounds", state.body->GetViewBounds());
		auto view = state.body->GetViewPosition();
		auto const& font = state.body->GetDisplayFont();
		out << "view_position\t" << view.x << '\t' << view.y << "\nfont_family_utf16_hex\t" << WrapUtf16(font.fontFamily)
			<< "\nfont\t" << font.size << '\t' << font.bold << '\t' << font.italic << '\t' << font.underline << '\t' << font.strikeline << '\t' << font.antialias << '\t' << font.verticalAntialias << '\n';
		int ancestor = 0;
		for (auto *node = state.document; node; node = node->GetParent()) {
			auto bounds = node->GetGlobalBounds();
			out << "ancestor\t" << ancestor++ << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\n';
			result.clip.x1 = (std::max)(result.clip.x1, bounds.x1);
			result.clip.y1 = (std::max)(result.clip.y1, bounds.y1);
			result.clip.x2 = (std::min)(result.clip.x2, bounds.x2);
			result.clip.y2 = (std::min)(result.clip.y2, bounds.y2);
			auto minimum = node->GetCachedMinSize();
			out << "ancestor_minimum\t" << ancestor - 1 << '\t' << minimum.x << '\t' << minimum.y << '\n';
		}
		rect("ancestor_bounds_intersection", result.clip);
		result.raw = out.str();
		return result;
	}
	void WorkspaceWrapReceipt(WorkspaceWrapState const& state, char const *phase, WorkspaceWrapAllocation const& layout, std::string const& owner, Rect const *caret = nullptr) {
		std::ofstream out("workspace-softwrap-receipt.tsv", std::ios::app);
		constexpr char const *stage_names[] = {"wide", "narrow", "restored"};
		out << "stage_name\t" << (state.stage < 3 ? stage_names[state.stage] : "finished") << '\n';
		out << "record\t" << state.stage << '\t' << phase << "\nsequence\t" << state.sequence << "\nelapsed_us\t"
			<< std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - state.started).count()
			<< "\nrequested_client\t" << (state.stage == 1 ? 760 : 1280) << "\t760\nrender_requests\t" << state.render_requests << "\nqueries\t" << state.queries << '\n'
			<< layout.raw << owner << "caret_present\t" << (caret != nullptr) << '\n';
		if (caret) out << "caret\t" << caret->x1 << '\t' << caret->y1 << '\t' << caret->x2 << '\t' << caret->y2 << '\n';
		out << std::flush;
		Require(static_cast<bool>(out), "Could not retain soft-wrap raw measurement receipt");
	}
	void CancelWorkspaceWrap() {
		if (!workspace_wrap) return;
		auto state = std::move(workspace_wrap);
		state->canceled = true;
		if (state->watchdog && state->watchdog->GetStatus() == INativeDelay::Pending && !state->watchdog->Cancel() && ui_failure.empty())
			ui_failure = "Could not cancel the soft-wrap watchdog";
		window->WindowReadyToClose.Detach(state->closing);
		window->WindowDestroying.Detach(state->destroying);
	}
	vl::Func<void()> WorkspaceWrapCallback(std::shared_ptr<WorkspaceWrapState> const& state, int phase) {
		std::weak_ptr<WorkspaceWrapState> weak = state;
		auto sequence = ++state->sequence;
		state->phase = phase;
		return [weak, sequence, phase] {
			if (auto live = weak.lock(); live && !live->canceled) live->owner->WorkspaceWrapStep(live, sequence, phase);
		};
	}
	void WorkspaceWrapStep(std::shared_ptr<WorkspaceWrapState> const& state, int sequence, int phase) {
		try {
			Require(workspace_wrap == state && state->sequence == sequence && state->phase == phase, "Soft-wrap callback identity or phase changed");
			Require(std::chrono::steady_clock::now() < state->deadline, "Soft-wrap fixed 10second deadline expired");
			auto *host = window->GetGraphicsHost();
			if (phase == 0) {
				window->SetClientSize(Size(state->stage == 1 ? 760 : 1280, 760));
				window->ForceCalculateSizeImmediately();
				auto owner = WorkspaceWrapOwner(*state);
				WorkspaceWrapReceipt(*state, "A_armed", WorkspaceWrapLayout(*state), owner);
				Require(owner == state->baseline_owner, "Soft-wrap resize changed ASS or Lua source/model/selection/history");
				host->InvokeAfterRendering(WorkspaceWrapCallback(state, 1));
				++state->render_requests;
				host->RequestRender();
			}
			else if (phase == 1) {
				auto owner = WorkspaceWrapOwner(*state);
				WorkspaceWrapReceipt(*state, "A_outer", WorkspaceWrapLayout(*state), owner);
				Require(owner == state->baseline_owner, "Soft-wrap setup render changed ASS or Lua source/model/selection/history");
				GetApplication()->InvokeInMainThread(window.get(), WorkspaceWrapCallback(state, 2));
			}
			else if (phase == 2) {
				state->allocations[state->stage] = WorkspaceWrapLayout(*state);
				auto owner = WorkspaceWrapOwner(*state);
				WorkspaceWrapReceipt(*state, "A_queued_B_armed", state->allocations[state->stage], owner);
				Require(owner == state->baseline_owner, "Soft-wrap setup changed ASS or Lua source/model/selection/history");
				host->InvokeAfterRendering(WorkspaceWrapCallback(state, 3));
				++state->render_requests;
				host->RequestRender();
			}
			else if (phase == 3) {
				auto before = WorkspaceWrapLayout(*state);
				auto owner = WorkspaceWrapOwner(*state);
				WorkspaceWrapReceipt(*state, "B_outer_before_query", before, owner);
				Require(before.raw == state->allocations[state->stage].raw, "Soft-wrap B render changed its measured allocation");
				Require(owner == state->baseline_owner, "Soft-wrap B render changed ASS or Lua source/model/selection/history");
				Require(before.body.Width() > 0 && before.body.Height() > 0 && before.body.x1 >= 0 && before.body.y1 >= 0 && before.body.x2 <= before.client.x && before.body.y2 <= before.client.y && before.document.Width() > 0 && before.document.Height() > 0 && before.clip.Width() > 0 && before.clip.Height() > 0, "Soft-wrap body/document bounds intersection is not a valid owned allocation");
				auto caret = state->body->GetCaretBounds(TextPos(0, state->body->GetText().Length()), true);
				++state->queries;
				auto after = WorkspaceWrapLayout(*state);
				auto after_owner = WorkspaceWrapOwner(*state);
				state->carets[state->stage] = caret;
				WorkspaceWrapReceipt(*state, "B_outer_after_query", after, after_owner, &caret);
				Require(after.raw == before.raw, "Soft-wrap first query changed its measured allocation");
				Require(after_owner == state->baseline_owner, "Soft-wrap query changed ASS or Lua source/model/selection/history");
				Require(caret.Width() >= 0 && caret.Height() > 0, "Soft-wrap first caret query has no valid geometry");
				if (++state->stage < 3)
					GetApplication()->InvokeInMainThread(window.get(), WorkspaceWrapCallback(state, 0));
				else {
					auto const& wide = state->allocations[0];
					auto const& narrow = state->allocations[1];
					auto const& restored = state->allocations[2];
					Require(state->render_requests == 6 && state->queries == 3, "Soft-wrap fixed render/query counts changed");
					Require(wide.client.x > narrow.client.x && wide.body.Width() > narrow.body.Width() && wide.document.Width() > narrow.document.Width() && restored.raw == wide.raw, "Soft-wrap actual wide/narrow/restored allocations do not establish the declared resize");
					Require(state->carets[1].y1 > state->carets[0].y1 && state->carets[2] == state->carets[0], "Declared long ASS paragraph did not soft-wrap and restore its visual endpoint");
					GetApplication()->InvokeInMainThread(window.get(), WorkspaceWrapCallback(state, 4));
				}
			}
			else {
				Require(phase == 4 && state->stage == 3, "Soft-wrap queued finale has an invalid phase");
				Pass("AssSoftWrapPreservesOwnerAndOffsets");
				auto finish = std::move(state->finish);
				CancelWorkspaceWrap();
				Require(ui_failure.empty(), ui_failure);
				finish();
			}
		}
		catch (std::exception const& error) {
			ui_failure = error.what();
			CancelWorkspaceWrap();
			if (editor) dialogs->decisions.push_back(agi::InteractionResult::No);
			window->Close();
		}
		catch (agi::Exception const& error) {
			ui_failure = error.GetMessage();
			CancelWorkspaceWrap();
			if (editor) dialogs->decisions.push_back(agi::InteractionResult::No);
			window->Close();
		}
	}
	void StartWorkspaceWrap(GuiDocumentViewer& body, GuiDocumentViewer& lua, std::function<void()> finish) {
		Require(!workspace_wrap, "A soft-wrap measurement is already active");
		std::vector<GuiGraphicsComposition *> documents;
		std::function<void(GuiGraphicsComposition *)> visit = [&](GuiGraphicsComposition *node) {
			if (node->GetOwnedElement().Cast<elements::GuiDocumentElement>()) documents.push_back(node);
			for (auto *child : node->Children()) visit(child);
		};
		visit(body.GetBoundsComposition());
		{
			std::ofstream admission("workspace-softwrap-admission.tsv");
			admission << "document_element_count\t" << documents.size() << '\n'
					  << std::flush;
			Require(static_cast<bool>(admission), "Could not retain soft-wrap document admission");
		}
		Require(documents.size() == 1, "Soft-wrap requires one public document element composition");
		auto state = std::make_shared<WorkspaceWrapState>();
		state->owner = this;
		state->body = &body;
		state->lua = &lua;
		state->document = documents.front();
		state->native = window->GetNativeWindow();
		state->ass_model = body.GetDocument();
		state->lua_model = lua.GetDocument();
		state->finish = std::move(finish);
		state->started = std::chrono::steady_clock::now();
		state->deadline = state->started + std::chrono::seconds(10);
		state->baseline_owner = WorkspaceWrapOwner(*state);
		workspace_wrap = state;
		std::weak_ptr<WorkspaceWrapState> weak = state;
		auto cancel = [weak](GuiGraphicsComposition *, GuiEventArgs&) { if (auto live = weak.lock(); live && !live->canceled) live->owner->CancelWorkspaceWrap(); };
		state->closing = window->WindowReadyToClose.AttachLambda(cancel);
		state->destroying = window->WindowDestroying.AttachLambda(cancel);
		state->watchdog = GetApplication()->DelayExecuteInMainThread([weak] {
			if (auto live = weak.lock(); live && !live->canceled) {
				auto *owner = live->owner;
				owner->ui_failure = "Soft-wrap fixed 10second render deadline expired";
				owner->CancelWorkspaceWrap();
				if (owner->editor) owner->dialogs->decisions.push_back(agi::InteractionResult::No);
				owner->window->Close();
			}
		},
																	 10000);
		WorkspaceWrapReceipt(*state, "baseline", WorkspaceWrapLayout(*state), state->baseline_owner);
		Require(body.GetDocument()->paragraphs.Count() == 1 && body.GetCaretBegin() == TextPos(0, 7) && body.GetCaretEnd() == TextPos(0, 5) && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !body.CanUndo() && !body.CanRedo(), "Soft-wrap baseline lost its one-paragraph reverse selection or clean history");
		GetApplication()->InvokeInMainThread(window.get(), WorkspaceWrapCallback(state, 0));
	}
	struct ActiveMenuTask {
		struct promise_type {
			std::exception_ptr failure;
			ActiveMenuTask get_return_object() { return ActiveMenuTask(std::coroutine_handle<promise_type>::from_promise(*this)); }
			[[nodiscard]] std::suspend_always initial_suspend() const noexcept { return {}; }
			[[nodiscard]] std::suspend_always final_suspend() const noexcept { return {}; }
			void return_void() const noexcept {}
			void unhandled_exception() noexcept { failure = std::current_exception(); }
		};
		std::coroutine_handle<promise_type> handle{};
		ActiveMenuTask() = default;
		explicit ActiveMenuTask(std::coroutine_handle<promise_type> value) : handle(value) {}
		ActiveMenuTask(ActiveMenuTask const&) = delete;
		ActiveMenuTask& operator=(ActiveMenuTask const&) = delete;
		ActiveMenuTask(ActiveMenuTask&& value) noexcept : handle(std::exchange(value.handle, {})) {}
		ActiveMenuTask& operator=(ActiveMenuTask&& value) noexcept {
			if (handle) handle.destroy();
			handle = std::exchange(value.handle, {});
			return *this;
		}
		~ActiveMenuTask() {
			if (handle) handle.destroy();
		}
	};
	struct ActiveMenuState {
		EditorSmoke *owner = nullptr;
		ActiveMenuTask task;
		GuiToolstripButton *menu = nullptr;
		GuiMenu *popup = nullptr;
		INativeWindow *native = nullptr;
		vl::Ptr<GuiDisposedFlag> main_disposed, popup_disposed;
		vl::Ptr<IGuiGraphicsEventHandler> closed, popup_destroying, closing, destroying;
		vl::Ptr<INativeDelay> watchdog;
		std::chrono::steady_clock::time_point started, deadline;
		std::function<void()> finish;
		std::function<void(char const *)> record;
		std::exception_ptr failure;
		int sequence = 0, close_requests = 0, closed_events = 0, resumes = 0;
		bool canceled = false, running = false, queued = false, waiting = false, close_seen = false;
	};
	std::shared_ptr<ActiveMenuState> active_menu;
	void ActiveMenuReceipt(ActiveMenuState const& state, char const *phase) {
		std::ofstream out("active-editor-menu-close.tsv", std::ios::app);
		out << "sequence\t" << state.sequence << "\nphase\t" << phase << "\nelapsed_us\t" << std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - state.started).count()
			<< "\ncounts\t" << state.close_requests << '\t' << state.closed_events << '\t' << state.resumes << "\nmain_disposed\t" << state.main_disposed->IsDisposed() << "\npopup_disposed\t" << state.popup_disposed->IsDisposed() << '\n';
		if (!state.popup_disposed->IsDisposed()) out << "popup_native_identity\t" << reinterpret_cast<std::uintptr_t>(state.native) << "\nnative_same\t" << (state.popup->GetNativeWindow() == state.native) << "\npopup_open\t" << state.popup->GetOpening() << "\nmenu_open\t" << state.menu->GetSubMenuOpening() << '\n';
		out << std::flush;
		Require(static_cast<bool>(out), "Could not retain owned popup-close evidence");
		if (state.record && !state.main_disposed->IsDisposed()) {
			auto stage = "menu-close-" + std::to_string(state.sequence) + "-" + phase;
			state.record(stage.c_str());
		}
	}
	void DetachActiveMenuClose(ActiveMenuState& state) {
		if ((state.closed || state.popup_destroying) && state.popup && state.popup_disposed && !state.popup_disposed->IsDisposed()) {
			state.popup->WindowClosed.Detach(state.closed);
			state.popup->WindowDestroying.Detach(state.popup_destroying);
		}
		state.closed = state.popup_destroying = nullptr;
	}
	void CancelActiveMenu() {
		if (!active_menu) return;
		auto state = active_menu;
		state->canceled = true;
		if (state->running) return;
		DetachActiveMenuClose(*state);
		if (!state->main_disposed->IsDisposed()) {
			window->WindowReadyToClose.Detach(state->closing);
			window->WindowDestroying.Detach(state->destroying);
		}
		if (state->watchdog && state->watchdog->GetStatus() == INativeDelay::Pending && !state->watchdog->Cancel() && ui_failure.empty()) ui_failure = "Could not cancel the active-menu watchdog";
		state->record = {};
		state->finish = {};
		state->task = ActiveMenuTask{};
		active_menu.reset();
	}
	void QueueActiveMenu(std::shared_ptr<ActiveMenuState> const& state) {
		if (state->queued) return;
		state->queued = true;
		std::weak_ptr<ActiveMenuState> weak = state;
		auto sequence = state->sequence;
		GetApplication()->InvokeInMainThread(nullptr, [weak, sequence] {
			if (auto live = weak.lock()) {
				if (live->owner->active_menu != live) return;
				live->queued = false;
				live->owner->ResumeActiveMenu(live, sequence);
			}
		});
	}
	void ResumeActiveMenu(std::shared_ptr<ActiveMenuState> const& state, int sequence) {
		if (state->running) {
			if (!state->canceled && !state->failure) state->failure = std::make_exception_ptr(std::runtime_error("Active-menu continuation reentered a running frame"));
			state->canceled = true;
			return;
		}
		try {
			Require(active_menu == state && state->sequence == sequence, "Active-menu continuation identity changed");
			if (state->failure) std::rethrow_exception(state->failure);
			if (state->canceled) {
				CancelActiveMenu();
				return;
			}
			if (state->waiting) ActiveMenuReceipt(*state, "queued_actual_closed");
			Require(std::chrono::steady_clock::now() < state->deadline, "Active-menu single 10second deadline expired");
			Require(!state->main_disposed->IsDisposed(), "The active-menu owner was destroyed");
			if (state->waiting) {
				Require(state->close_seen && !state->popup_disposed->IsDisposed() && state->menu->GetSubMenu() == state->popup && state->popup->GetNativeWindow() == state->native && !state->popup->GetOpening() && !state->menu->GetSubMenuOpening(), "The owned popup did not reach its exact native closed boundary");
				DetachActiveMenuClose(*state);
				state->waiting = false;
				++state->resumes;
			}
			state->running = true;
			state->task.handle.resume();
			state->running = false;
			if (state->task.handle.done() && state->task.handle.promise().failure) std::rethrow_exception(state->task.handle.promise().failure);
			if (state->failure) std::rethrow_exception(state->failure);
			if (state->canceled) {
				CancelActiveMenu();
				return;
			}
			Require(std::chrono::steady_clock::now() < state->deadline, "Active-menu single 10second deadline expired");
			if (state->task.handle.done()) {
				auto finish = std::move(state->finish);
				CancelActiveMenu();
				Require(ui_failure.empty(), ui_failure);
				finish();
			}
		}
		catch (...) {
			state->running = false;
			try {
				throw;
			}
			catch (agi::Exception const& error) {
				if (ui_failure.empty()) ui_failure = error.GetMessage();
			}
			catch (std::exception const& error) {
				if (ui_failure.empty()) ui_failure = error.what();
			}
			CancelActiveMenu();
			if (editor) dialogs->decisions.push_back(agi::InteractionResult::No);
			window->Close();
		}
	}
	struct ActiveMenuClose {
		std::weak_ptr<ActiveMenuState> weak;
		GuiToolstripButton *menu;
		std::function<void()> action, after;
		[[nodiscard]] bool await_ready() const noexcept { return false; }
		void await_suspend(std::coroutine_handle<>) {
			auto state = weak.lock();
			Require(state && !state->canceled && !state->waiting, "Owned popup close has no active coroutine owner");
			Require(std::chrono::steady_clock::now() < state->deadline, "Active-menu single 10second deadline expired");
			state->menu = menu;
			state->popup = menu->GetSubMenu();
			state->popup_disposed = state->popup ? state->popup->GetDisposedFlag() : nullptr;
			Require(state->popup && !state->popup_disposed->IsDisposed() && state->popup->GetOpening() && menu->GetSubMenuOpening(), "Owned popup close was armed without an open popup");
			state->native = state->popup->GetNativeWindow();
			Require(state->native != nullptr, "Owned popup close has no native identity");
			state->waiting = true;
			state->close_seen = false;
			auto sequence = ++state->sequence;
			state->closed = state->popup->WindowClosed.AttachLambda([weak = weak, sequence](auto *, auto&) {
				if (auto live = weak.lock(); live && !live->canceled) {
					try {
						Require(live->sequence == sequence && live->waiting && !live->close_seen, "Owned popup emitted an unexpected close event");
						live->close_seen = true;
						++live->closed_events;
						live->owner->ActiveMenuReceipt(*live, "closed_event");
					}
					catch (...) {
						if (!live->failure) live->failure = std::current_exception();
					}
					live->owner->QueueActiveMenu(live);
				}
			});
			state->popup_destroying = state->popup->WindowDestroying.AttachLambda([weak = weak](auto *, auto&) {
				if (auto live = weak.lock(); live && !live->canceled) {
					if (!live->failure) live->failure = std::make_exception_ptr(std::runtime_error("Owned popup was destroyed while awaiting close"));
					live->owner->QueueActiveMenu(live);
				}
			});
			state->owner->ActiveMenuReceipt(*state, "before_close");
			if (action) action();
			state->owner->ActiveMenuReceipt(*state, "after_command_before_close");
			++state->close_requests;
			menu->SetSubMenuOpening(false);
		}
		void await_resume() {
			if (after) after();
		}
	};
	void StartActiveEditorCommands(aegisub::gacui::WorkspaceLayout& layout, std::function<void()> finish) {
		Require(!active_menu, "An active-menu coroutine is already running");
		auto state = std::make_shared<ActiveMenuState>();
		state->owner = this;
		state->main_disposed = window->GetDisposedFlag();
		state->started = std::chrono::steady_clock::now();
		state->deadline = state->started + std::chrono::seconds(10);
		state->finish = std::move(finish);
		active_menu = state;
		state->task = ActiveEditorCommandChecks(layout);
		std::weak_ptr<ActiveMenuState> weak = state;
		auto cancel = [weak](auto *, auto&) {
			if (auto live = weak.lock(); live && !live->canceled) {
				live->canceled = true;
				if (!live->failure) live->failure = std::make_exception_ptr(std::runtime_error("Active-menu owner closed before completion"));
				live->owner->QueueActiveMenu(live);
			}
		};
		state->closing = window->WindowReadyToClose.AttachLambda(cancel);
		state->destroying = window->WindowDestroying.AttachLambda(cancel);
		state->watchdog = GetApplication()->DelayExecuteInMainThread([weak] {
			if (auto live = weak.lock(); live && !live->canceled) {
				live->canceled = true;
				if (!live->failure) live->failure = std::make_exception_ptr(std::runtime_error("Active-menu single 10second deadline expired"));
				live->owner->QueueActiveMenu(live);
			}
		},
																	 10000);
		QueueActiveMenu(state);
	}
	ActiveMenuTask ActiveEditorCommandChecks(aegisub::gacui::WorkspaceLayout& layout) {
		auto *body = editor->GetTextEditor();
		auto *lua = workspace_lua;
		auto mounts = layout.GetEditorMounts();
		Require(mounts.edit_menu && mounts.text_command_buttons[0] && mounts.text_command_buttons[1] && mounts.text_command_buttons[2], "Real XML Edit menu text commands are missing");
		auto ass_model = body->GetDocument(), lua_model = lua->GetDocument();
		auto view_state = [&](GuiDocumentViewer *control, vl::Ptr<DocumentModel> const& model) {
			std::ostringstream out;
			auto a = control->GetCaretBegin(), b = control->GetCaretEnd();
			out << "text_utf16_hex\t" << WrapUtf16(control->GetText()) << "\nmodel_same\t" << (control->GetDocument() == model)
				<< "\nparagraphs\t" << control->GetDocument()->paragraphs.Count() << "\nselection\t" << a.row << '\t' << a.column << '\t' << b.row << '\t' << b.column
				<< "\nselection_utf16_hex\t" << WrapUtf16(control->GetSelectionText()) << "\nmode_enabled_visible\t" << static_cast<int>(control->GetEditMode()) << '\t' << control->GetVisuallyEnabled() << '\t' << control->GetVisible() << "\nlocal_history\t" << control->CanUndo() << '\t' << control->CanRedo() << '\t' << control->GetModified() << '\n';
			return out.str();
		};
		auto lua_state = [&] { return view_state(lua, lua_model); };
		auto ass_state = [&] {
			std::ostringstream out;
			auto bookmark = ui_document.TextSelection();
			out << view_state(body, ass_model) << "domain_source_utf16_hex\t" << WrapUtf16(ToGac(ui_document.ActiveText()))
				<< "\ndomain_history\t" << ui_document.Revision() << '\t' << ui_document.CommittedRevision() << '\t' << ui_document.IsModified() << '\t' << ui_document.CanUndo() << '\t' << ui_document.CanRedo()
				<< "\nbookmark\t" << bookmark.insertion_point << '\t' << bookmark.selection_start << '\t' << bookmark.selection_end << "\nactive_row\t" << ui_document.ActiveRow() << "\nselected_rows";
			for (auto row : ui_document.SelectedRows()) out << '\t' << row;
			for (auto const& row : ui_document.QueryRows(0, ui_document.RowCount()).rows) out << "\nrow_text_utf16_hex\t" << WrapUtf16(ToGac(row.text));
			out << '\n';
			return out.str();
		};
		Require(!ui_document.CanUndo() && ui_document.CanRedo() && !ui_document.IsModified() && !body->CanUndo() && !body->CanRedo(), "Active-command entry lost the exact saved ASS redo checkpoint from ShiftEnter Undo");
		auto const ass_entry = ass_state();
		auto record = [&](char const *stage) {
			std::ofstream out("active-editor-command-state.tsv", std::ios::app);
			out << "stage\t" << stage << "\nactive_is_ass\t" << (editor->GetActiveTextEditor() == body) << "\nactive_is_lua\t" << (editor->GetActiveTextEditor() == lua)
				<< "\nlogical_focus_is_ass\t" << (window->GetGraphicsHost()->GetFocusedComposition() == body->GetFocusableComposition()) << "\nlogical_focus_is_lua\t" << (window->GetGraphicsHost()->GetFocusedComposition() == lua->GetFocusableComposition()) << "\nowner\tass\n"
				<< ass_state() << "owner\tlua\n"
				<< lua_state() << std::flush;
			for (std::size_t i = 0; i < mounts.text_command_buttons.size(); ++i) {
				constexpr char const *ids[] = {"edit/text/undo", "edit/text/redo", "edit/text/select/all"};
				auto query = editor->QueryCommand(ids[i]);
				out << "command\t" << ids[i] << '\t' << query.exists << '\t' << query.enabled << '\t' << mounts.text_command_buttons[i]->GetEnabled() << '\n';
			}
			out << "popup_open\t" << mounts.edit_menu->GetSubMenuOpening() << '\n'
				<< std::flush;
			Require(static_cast<bool>(out), "Could not retain active-editor command owner state");
		};
		active_menu->record = record;
		std::weak_ptr<ActiveMenuState> menu_lifetime = active_menu;
		auto activate = [&](bool use_lua) {
			ShowWorkspaceEditor(use_lua);
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			Require(window->GetGraphicsHost()->SetFocus((use_lua ? lua : body)->GetFocusableComposition()) && editor->GetActiveTextEditor() == (use_lua ? lua : body), "Cannot activate the requested persistent text command owner");
		};
		constexpr std::array<char const *, 3> commands = {"edit/text/undo", "edit/text/redo", "edit/text/select/all"};
		auto menu_open = [&] {
			auto *active = editor->GetActiveTextEditor();
			mounts.edit_menu->SetSubMenuOpening(true);
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			Require(mounts.edit_menu->GetSubMenuOpening() && mounts.edit_menu->GetSubMenu()->GetOpening() && editor->GetActiveTextEditor() == active, "The actual Edit popup did not open without stealing its text owner");
			for (std::size_t i = 0; i < commands.size(); ++i) {
				auto state = editor->QueryCommand(commands[i]);
				Require(state.exists && mounts.text_command_buttons[i]->GetEnabled() == state.enabled, "Actual Edit menu item enablement differs from its dynamic command query");
			}
		};
		auto menu_click = [&](std::size_t index) {
			menu_open();
			auto *button = mounts.text_command_buttons[index];
			Require(editor->QueryCommand(commands[index]).enabled && button->GetEnabled(), "The requested generic text menu command is disabled");
			return ActiveMenuClose{.weak = menu_lifetime, .menu = mounts.edit_menu, .action = [button] {
				GuiEventArgs args(button->GetBoundsComposition());
				button->Clicked.Execute(args); }, .after = [&] { Require(!mounts.edit_menu->GetSubMenuOpening(), "The owned Edit popup remained open after its command"); }};
		};
		auto *commands_option = OPT_SET("Subtitle/Edit Box/Command Buttons/Commands");
		auto *commands_enabled = OPT_SET("Subtitle/Edit Box/Command Buttons/Enabled");
		auto const original_commands = commands_option->GetListString();
		auto const original_commands_enabled = commands_enabled->GetBool();
		commands_option->SetListString({"edit/text/undo", "edit/text/redo"});
		commands_enabled->SetBool(true);
		DrainMainThreadQueue();
		auto configured_button = [&](std::string const& id) {
			for (auto const& [name, button] : editor->GetCommandButtons())
				if (name == id) return button;
			throw std::runtime_error("Configured generic text command button was not created");
		};
		auto configured_click = [&](std::string const& id) {
			auto *button = configured_button(id);
			Require(button->GetEnabled() && editor->QueryCommand(id).enabled, "Configured text command button is disabled for its current owner");
			GuiEventArgs args(button->GetBoundsComposition());
			button->Clicked.Execute(args);
		};
		aegisub::gacui::smoke::OwnedKeyIo io(*window);
		activate(true);
		io.Run(L"!KeyPress:Ctrl+End");
		auto const lua_before = lua->GetText();
		auto const lua_before_begin = lua->GetCaretBegin(), lua_before_end = lua->GetCaretEnd();
		Require(lua->GetDocument()->paragraphs.Count() == 9 && lua_before_end == TextPos(8, 1), "The generic command fixture is not the exact prior nine-paragraph Unicode Lua workflow");
		record("lua-before-native-P");
		io.Run(L"!Type:P");
		record("lua-after-native-P");
		Require(lua->GetText() == lua_before + L"P" && lua->GetCaretBegin() == TextPos(8, 2) && lua->GetCaretEnd() == TextPos(8, 2) && lua->CanUndo() && !lua->CanRedo(), "Lua command fixture did not add one native P at its declared endpoint");
		auto const ass_during_buttons = ass_state();
		Require(configured_button("edit/text/undo")->GetEnabled() && !configured_button("edit/text/redo")->GetEnabled(), "Lua native input did not publish configured generic command state");
		configured_click("edit/text/undo");
		record("lua-configured-undo-before-new-input");
		Require(lua->GetText() == lua_before && lua->GetCaretBegin() == lua_before_begin && lua->GetCaretEnd() == lua_before_end && configured_button("edit/text/redo")->GetEnabled() && ass_state() == ass_during_buttons, "Configured generic Undo did not preserve the exact other owner or expose Redo");
		io.Run(L"!Type:P");
		record("lua-native-input-clears-configured-redo");
		Require(lua->GetText() == lua_before + L"P" && lua->GetCaretEnd() == TextPos(8, 2) && configured_button("edit/text/undo")->GetEnabled() && !configured_button("edit/text/redo")->GetEnabled() && ass_state() == ass_during_buttons, "Lua native history change did not immediately clear configured Redo without a manual refresh");
		configured_click("edit/text/undo");
		configured_click("edit/text/redo");
		record("lua-configured-redo");
		Require(lua->GetText() == lua_before + L"P" && lua->GetSelectionText() == L"P" && configured_button("edit/text/undo")->GetEnabled() && !configured_button("edit/text/redo")->GetEnabled() && ass_state() == ass_during_buttons, "Configured generic Undo/Redo changed ASS or failed the native Lua source/selection");
		activate(false);
		Require(ass_state() == ass_entry && !configured_button("edit/text/undo")->GetEnabled() && configured_button("edit/text/redo")->GetEnabled() && editor->QueryCommand("edit/text/undo").exists && !editor->QueryCommand("edit/text/undo").enabled && editor->QueryCommand("edit/text/redo").exists && editor->QueryCommand("edit/text/redo").enabled, "Configured generic commands did not retain the exact independent ASS Undo/Redo capability after Lua input");
		io.Run(L"!KeyPress:Ctrl+End");
		ui_document.EndTextEdit();
		auto const ass_before = ui_document.ActiveText();
		auto const ass_before_bookmark = ui_document.TextSelection();
		auto const ass_before_revision = ui_document.Revision();
		io.Run(L"!Type:G");
		ui_document.EndTextEdit();
		record("ass-after-native-G");
		auto const ass_edited_bookmark = ui_document.TextSelection();
		Require(ui_document.ActiveText() == ass_before + "G" && ui_document.Revision() == ass_before_revision + 1 && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.IsModified() && !body->CanUndo() && !body->CanRedo(), "ASS command fixture did not retain one global G edit and empty native history");
		activate(true);
		auto const ass_during_lua = ass_state();
		co_await menu_click(0);
		record("lua-generic-undo");
		Require(lua->GetText() == lua_before && lua->GetCaretBegin() == lua_before_begin && lua->GetCaretEnd() == lua_before_end && lua->CanRedo() && lua->GetModified() && ass_state() == ass_during_lua, "Generic Lua Undo changed the wrong transaction or the ASS owner");
		co_await menu_click(1);
		record("lua-generic-redo");
		Require(lua->GetText() == lua_before + L"P" && lua->GetSelectionText() == L"P" && lua->GetCaretBegin() == TextPos(8, 1) && lua->GetCaretEnd() == TextPos(8, 2) && lua->CanUndo() && !lua->CanRedo() && ass_state() == ass_during_lua, "Generic Lua Redo failed its exact source/selection or changed ASS");
		auto const lua_selected_p = lua_state();
		co_await menu_click(2);
		record("lua-generic-select-all");
		Require(lua->GetText() == lua_before + L"P" && lua->GetSelectionText() == lua_before + L"P" && lua->GetCaretBegin() == TextPos(0, 0) && lua->GetCaretEnd() == TextPos(8, 2) && lua->GetDocument()->paragraphs.Count() == 9 && lua->CanUndo() && !lua->CanRedo() && lua->GetModified() && ass_state() == ass_during_lua, "Generic SelectAll did not select the exact nine-paragraph Unicode text without changing either history");
		lua->SetCaret(TextPos(8, 1), TextPos(8, 2));
		Require(lua_state() == lua_selected_p, "Restoring the Lua selection changed its model/history/source");
		activate(false);
		auto const lua_during_ass = lua_state();
		auto revision = ui_document.Revision();
		co_await menu_click(0);
		record("ass-generic-undo");
		Require(ui_document.ActiveText() == ass_before && FromGac(body->GetText()) == ass_before && ui_document.Revision() == revision + 1 && !ui_document.CanUndo() && ui_document.CanRedo() && !ui_document.IsModified() && !body->CanUndo() && !body->CanRedo() && lua_state() == lua_during_ass, "Generic ASS Undo did not use only the saved global history owner");
		RequireBookmark(ui_document, ass_before_bookmark);
		revision = ui_document.Revision();
		co_await menu_click(1);
		record("ass-generic-redo");
		Require(ui_document.ActiveText() == ass_before + "G" && FromGac(body->GetText()) == ass_before + "G" && ui_document.Revision() == revision + 1 && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.IsModified() && !body->CanUndo() && !body->CanRedo() && lua_state() == lua_during_ass, "Generic ASS Redo changed Lua or created competing native history");
		RequireBookmark(ui_document, ass_edited_bookmark);
		Pass("ActiveEditorGenericHistoryAndSelectionIsolateBothOwners");

		activate(true);
		auto const lua_during_global = lua_state();
		revision = ui_document.Revision();
		Require(editor->ExecuteCommand("edit/undo"), "Legacy global Undo command was not consumed");
		record("legacy-global-undo-with-lua-active");
		Require(ui_document.ActiveText() == ass_before && ui_document.Revision() == revision + 1 && !ui_document.CanUndo() && ui_document.CanRedo() && !ui_document.IsModified() && !body->CanUndo() && !body->CanRedo() && lua_state() == lua_during_global, "Legacy global Undo no longer belongs only to the subtitle document");
		RequireBookmark(ui_document, ass_before_bookmark);
		activate(true);
		revision = ui_document.Revision();
		Require(editor->ExecuteCommand("edit/redo"), "Legacy global Redo command was not consumed");
		record("legacy-global-redo-with-lua-active");
		Require(ui_document.ActiveText() == ass_before + "G" && ui_document.Revision() == revision + 1 && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.IsModified() && lua_state() == lua_during_global, "Legacy global Redo changed the Lua owner");
		RequireBookmark(ui_document, ass_edited_bookmark);
		activate(true);
		std::vector<std::string> row_texts;
		for (auto const& row : ui_document.QueryRows(0, ui_document.RowCount()).rows) row_texts.push_back(row.text);
		revision = ui_document.Revision();
		auto const committed = ui_document.CommittedRevision();
		Require(editor->ExecuteCommand("subtitle/select/all"), "Legacy subtitle row SelectAll command was not consumed");
		record("legacy-subtitle-row-select-all");
		std::vector<std::string> selected_texts;
		std::vector<int> expected_rows;
		expected_rows.reserve(static_cast<std::size_t>(ui_document.RowCount()));
		for (auto const& row : ui_document.QueryRows(0, ui_document.RowCount()).rows) selected_texts.push_back(row.text);
		for (int i = 0; i < ui_document.RowCount(); ++i) expected_rows.push_back(i);
		Require(ui_document.SelectedRows() == expected_rows && selected_texts == row_texts && ui_document.Revision() == revision + 1 && ui_document.CommittedRevision() == committed && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.IsModified() && lua_state() == lua_during_global, "Legacy SelectAll stopped selecting subtitle rows or changed text/history");
		Pass("ExplicitSubtitleCommandsRemainGlobalWithLuaActive");

		activate(true);
		auto const capability_ass = ass_state(), capability_lua = lua_state();
		auto const capability_begin = lua->GetCaretBegin(), capability_end = lua->GetCaretEnd();
		auto capabilities = [&](std::array<bool, 3> expected, char const *stage) {
			auto const before_ass = ass_state(), before_lua = lua_state();
			menu_open();
			record(stage);
			for (std::size_t i = 0; i < commands.size(); ++i) Require(editor->QueryCommand(commands[i]).enabled == expected[i] && mounts.text_command_buttons[i]->GetEnabled() == expected[i], "Active text command capability or actual menu state is incorrect");
			return ActiveMenuClose{.weak = menu_lifetime, .menu = mounts.edit_menu, .action = {}, .after = [&, expected, stage, before_ass, before_lua] {
									   for (std::size_t i = 0; i < commands.size(); ++i)
										   if (!expected[i]) Require(editor->ExecuteCommand(commands[i]), "Disabled known text command was not consumed");
									   record(stage);
									   Require(ass_state() == before_ass && lua_state() == before_lua, "Disabled text command execution changed a document owner");
								   }};
		};
		Require(window->GetGraphicsHost()->ClearFocus() && !editor->GetActiveTextEditor(), "No-active capability fixture retained a focused document");
		DrainMainThreadQueue();
		co_await capabilities({false, false, false}, "capability-no-active");
		activate(true);
		lua->SetEditMode(GuiDocumentEditMode::Selectable);
		co_await capabilities({false, false, true}, "capability-selectable");
		co_await menu_click(2);
		record("selectable-generic-select-all");
		Require(lua->GetText() == lua_before + L"P" && lua->GetSelectionText() == lua_before + L"P" && lua->GetCaretBegin() == TextPos(0, 0) && lua->GetCaretEnd() == TextPos(8, 2) && !lua->CanUndo() && !lua->CanRedo() && lua->GetModified() && ass_state() == capability_ass, "Selectable text mode did not retain a pure full-document selection command");
		lua->SetCaret(capability_begin, capability_end);
		lua->SetEditMode(GuiDocumentEditMode::Editable);
		Require(lua->CanUndo() && !lua->CanRedo() && ass_state() == capability_ass && lua_state() == capability_lua, "Restoring Editable after Selectable changed persistent source/selection/history");
		lua->SetEditMode(GuiDocumentEditMode::ViewOnly);
		co_await capabilities({false, false, false}, "capability-view-only");
		lua->SetEditMode(GuiDocumentEditMode::Editable);
		activate(true);
		lua->SetEnabled(false);
		co_await capabilities({false, false, false}, "capability-disabled");
		lua->SetEnabled(true);
		activate(true);
		lua->SetVisible(false);
		Require(window->GetGraphicsHost()->GetFocusedComposition() == lua->GetFocusableComposition(), "Hiding Lua did not retain the intended actual-focus negative fixture");
		co_await capabilities({false, false, false}, "capability-hidden-focused-viewer");
		lua->SetVisible(true);
		activate(true);
		Require(ass_state() == capability_ass && lua_state() == capability_lua, "Restoring the hidden focused viewer changed an owner");
		editor->SetExternalCommandsBlocked([] { return true; });
		co_await capabilities({false, false, false}, "capability-owner-blocked");
		editor->SetExternalCommandsBlocked({});
		activate(true);
		Require(ass_state() == capability_ass && lua_state() == capability_lua, "Capability-state probes changed persistent source/model/selection/history");
		commands_option->SetListString(original_commands);
		commands_enabled->SetBool(original_commands_enabled);
		DrainMainThreadQueue();
		Require(ass_state() == capability_ass && lua_state() == capability_lua, "Restoring configured command buttons changed an editor owner");
		Require(active_menu->sequence == 12 && active_menu->close_requests == 12 && active_menu->closed_events == 12 && active_menu->resumes == 12, "Active-menu sequence did not complete all twelve one-shot closes");
		Pass("ActiveEditorCommandQueriesAndEditMenuRespectCapabilities");
	}
	void WorkspaceInputBoundaryChecks(aegisub::gacui::WorkspaceLayout& layout, IGuiShortcutKeyManager *previous_manager, bool active_commands = false) {
		auto *body = editor->GetTextEditor();
		auto *lua = workspace_lua;
		Require(body == layout.GetEditorMounts().panel.body && lua && lua != body, "Workspace did not use its real XML ASS body and fixture-owned multiline viewer mounts");
		Require(body->GetBoundsComposition()->GetRelatedGraphicsHost() == window->GetGraphicsHost() && lua->GetBoundsComposition()->GetRelatedGraphicsHost() == window->GetGraphicsHost(), "Workspace editors do not share one native host");
		auto activate = [this, layout = &layout, body, lua](bool use_lua) {
			ShowWorkspaceEditor(use_lua);
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			auto *target = use_lua ? lua : body;
			Require(window->GetGraphicsHost()->SetFocus(target->GetFocusableComposition()), "Cannot focus the selected persistent workspace editor");
			Require(editor->GetActiveTextEditor() == target, "Actual focused workspace editor differs from the active text owner");
			auto bounds = target->GetBoundsComposition()->GetGlobalBounds();
			auto client = window->GetClientSize();
			Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y, "Visible workspace editor is outside its native client allocation");
		};
		auto const lua_seed = ToGac("function greet(name)\r\n  local label = \"Hello 字 é 😀\"\r\n  -- Unicode comment\r\n  return label .. name\r\nend\r\nprint(greet(\"Lua\"))");
		lua->LoadTextAndClearUndoRedo(lua_seed);
		lua->NotifyModificationSaved();
		auto lua_model = lua->GetDocument();
		activate(false);
		Require(body->GetDocument()->paragraphs.Count() == 1 && !body->GetAcceptTabInput() && lua->GetAcceptTabInput(), "Workspace ASS/Lua paragraph or Tab profiles differ from their declared policy");
		Pass("WorkspaceMountedEditorsShareOneNativeHost");

		aegisub::gacui::smoke::OwnedKeyIo io(*window);
		auto const ass_seed = ui_document.ActiveText();
		io.Run(L"!KeyPress:Ctrl+End");
		io.Run(L"!Type:Q");
		auto const ass_edited = ass_seed + "Q";
		auto const ass_revision = ui_document.Revision();
		auto const ass_committed = ui_document.CommittedRevision();
		auto const ass_selection = ui_document.TextSelection();
		Require(ui_document.ActiveText() == ass_edited && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.IsModified() && !body->CanUndo() && !body->CanRedo(), "ASS native input did not retain one global history owner");
		activate(true);
		io.Run(L"!KeyPress:Ctrl+End");
		io.Run(L"!KeyPress:Enter");
		Require(lua->GetText() == lua_seed + L"\r\n" && lua->CanUndo(), "Same-window Lua Enter did not stay native");
		io.Run(L"!KeyPress:Ctrl+Z");
		Require(lua->GetText() == lua_seed && !lua->CanUndo() && lua->CanRedo() && !lua->GetModified(), "Lua CtrlZ did not restore its local saved state");
		io.Run(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == ass_edited && ui_document.Revision() == ass_revision && ui_document.CommittedRevision() == ass_committed && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.IsModified(), "Empty Lua local Undo leaked into ASS global Undo");
		RequireBookmark(ui_document, ass_selection);
		io.Run(L"!KeyPress:Ctrl+Y");
		Require(lua->GetText() == lua_seed + L"\r\n" && lua->GetSelectionText() == L"\r\n", "Lua CtrlY did not restore its selected newline");
		io.Run(L"!KeyPress:Ctrl+End");
		io.Run(L"!Type:Z");
		auto const lua_edited = lua_seed + L"\r\nZ";
		auto const lua_begin = lua->GetCaretBegin(), lua_end = lua->GetCaretEnd();
		activate(false);
		io.Run(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == ass_seed && !ui_document.CanUndo() && ui_document.CanRedo() && !ui_document.IsModified(), "ASS CtrlZ did not use its global saved checkpoint");
		Require(lua->GetText() == lua_edited && lua->GetDocument() == lua_model && lua->GetCaretBegin() == lua_begin && lua->GetCaretEnd() == lua_end && lua->CanUndo() && !lua->CanRedo() && lua->GetModified(), "ASS history mutated the persistent Lua owner");
		io.Run(L"!KeyPress:Ctrl+Y");
		Require(ui_document.ActiveText() == ass_edited && !ui_document.CanRedo() && ui_document.IsModified(), "ASS CtrlY failed in the shared window");
		RequireBookmark(ui_document, ass_selection);
		Pass("WorkspaceFocusedEditorRoutesUndoRedo");

		activate(true);
		int fallback_down = 0, fallback_tab_down = 0;
		auto fallback_handler = lua->GetFocusableComposition()->GetEventReceiver()->keyDown.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& args) { if(args.code == VKEY::KEY_F12) ++fallback_down; if(args.code == VKEY::KEY_TAB) ++fallback_tab_down; });
		auto detach_fallback = agi::make_scope_exit([&] { lua->GetFocusableComposition()->GetEventReceiver()->keyDown.Detach(fallback_handler); });
		auto const fallback_revision = ui_document.Revision(), fallback_committed = ui_document.CommittedRevision();
		auto const fallback_selection = ui_document.TextSelection();
		auto const fallback_begin = lua->GetCaretBegin(), fallback_end = lua->GetCaretEnd();
		auto const fallback_undo = lua->CanUndo(), fallback_redo = lua->CanRedo(), fallback_dirty = lua->GetModified();
		io.Run(L"!KeyPress:F12");
		Require(fallback_down == 1 && lua->GetText() == lua_edited && lua->GetDocument() == lua_model && lua->GetCaretBegin() == fallback_begin && lua->GetCaretEnd() == fallback_end && lua->CanUndo() == fallback_undo && lua->CanRedo() == fallback_redo && lua->GetModified() == fallback_dirty && ui_document.ActiveText() == ass_edited && ui_document.Revision() == fallback_revision && ui_document.CommittedRevision() == fallback_committed && ui_document.CanUndo() && !ui_document.CanRedo() && ui_document.IsModified(), "Unbound key did not fall through exactly once without changing either current owner");
		RequireBookmark(ui_document, fallback_selection);
		Pass("WorkspaceUnboundKeyFallsBackToFocusedLua");

		auto reopen = [this, activate](char const *path) {
			activate(true);
			DrainMainThreadQueue();
			Require(!loader.IsLoading(), "Reopen queue isolation began with an active loader");
			if (ui_document.IsModified()) dialogs->decisions.push_back(agi::InteractionResult::No);
			Open(path);
			PumpCompletion();
			Require(ui_document.Path().filename() == path && !ui_document.CanUndo() && !ui_document.CanRedo() && !ui_document.IsModified(), "Workspace product Open did not complete a clean rebind");
			activate(false);
		};
		WriteStyleOverrideFixture();
		reopen("style-toggle.ass");
		auto const short_seed = ui_document.ActiveText();
		body->SetCaret(TextPos(0, 7), TextPos(0, 5));
		auto const replacement_before = ui_document.TextSelection();
		auto const replacement_revision = ui_document.Revision();
		Require(editor->ReplaceBodySelection("你😀\r\nA\nB\rC\\NEND"), "Application-owned ASS replacement was not accepted");
		auto const normalized = std::string(R"({\u1}你😀\NA\NB\NC\NEND 🌏\N日本語, café)");
		Require(ui_document.ActiveText() == normalized && FromGac(body->GetText()) == normalized && body->GetDocument()->paragraphs.Count() == 1 && ui_document.Revision() == replacement_revision + 1 && !body->CanUndo() && !body->CanRedo(), "Application-owned replacement failed its exact ASS normalization/global-history contract");
		Require(body->GetCaretBegin() == TextPos(0, 22) && body->GetCaretEnd() == TextPos(0, 22), "Application-owned replacement restored incorrect normalized UTF16 offsets");
		io.Run(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == short_seed && FromGac(body->GetText()) == short_seed && !ui_document.CanUndo() && ui_document.CanRedo() && !ui_document.IsModified() && body->GetCaretBegin() == TextPos(0, 7) && body->GetCaretEnd() == TextPos(0, 5), "One global Undo failed to restore the exact reverse ASS selection");
		RequireBookmark(ui_document, replacement_before);
		io.Run(L"!KeyPress:Ctrl+Y");
		Require(ui_document.ActiveText() == normalized && body->GetCaretBegin() == TextPos(0, 22) && body->GetCaretEnd() == TextPos(0, 22) && !ui_document.CanRedo(), "Global Redo failed to restore the normalized ASS replacement");
		reopen("style-toggle.ass");
		body->SetCaret(TextPos(0, 7), TextPos(0, 5));
		body->SetSelectionText(L"a\r\nb\n\nc");
		auto const raw_expected = std::string(R"({\u1}a b  c 🌏\N日本語, café)");
		Require(ui_document.ActiveText() == raw_expected && FromGac(body->GetText()) == raw_expected && body->GetDocument()->paragraphs.Count() == 1 && !body->CanUndo() && !body->CanRedo(), "Raw stock ASS replacement did not use the independent singleline-space policy");
		io.Run(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == short_seed && !ui_document.CanUndo() && ui_document.CanRedo() && !ui_document.IsModified(), "Raw stock replacement added more than one global Undo transaction");
		Pass("AssSingleParagraphReplacementNormalizesPhysicalLineBreaks");

		reopen("style-toggle.ass");
		body->SetCaret(TextPos(0, 7), TextPos(0, 5));
		io.Run(L"!KeyPress:Shift+Enter");
		auto const break_expected = std::string(R"({\u1}\N 🌏\N日本語, café)");
		Require(ui_document.ActiveText() == break_expected && FromGac(body->GetText()) == break_expected && body->GetDocument()->paragraphs.Count() == 1 && body->GetCaretEnd() == TextPos(0, 7), "ASS ShiftEnter did not replace its reverse selection with a literal break");
		io.Run(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == short_seed && !ui_document.CanUndo() && !ui_document.IsModified(), "ASS ShiftEnter did not remain one global transaction");
		body->SetCaret(TextPos(0, 0), TextPos(0, 0));
		io.Run(L"!KeyPress:Enter");
		Require(ui_document.ActiveRow() == 1 && ui_document.ActiveText() == "kept comment" && body->GetDocument()->paragraphs.Count() == 1 && !ui_document.IsModified(), "ASS Enter fell through to a native paragraph instead of its configured subtitle command");
		auto const before_tab = body->GetText();
		WorkspaceTabReceipt("ass-before-tab-key", before_tab);
		io.Run(L"!KeyPress:Tab");
		WorkspaceTabReceipt("ass-after-tab-key", before_tab);
		io.Run(L"!Type:\t");
		WorkspaceTabReceipt("ass-after-tab-char", before_tab);
		Require(body->GetText() == before_tab && !ui_document.IsModified() && editor->GetActiveTextEditor() != body, "ASS Tab did not preserve text while traversing focus");
		activate(true);
		io.Run(L"!KeyPress:Ctrl+End");
		io.Run(L"!KeyPress:Enter");
		io.Run(L"!KeyPress:Shift+Enter");
		auto const before_tab_key_text = lua->GetText();
		auto const before_tab_key_ass = ui_document.ActiveText();
		auto const before_tab_key_revision = ui_document.Revision();
		auto const before_tab_key_count = fallback_tab_down;
		io.Run(L"!KeyPress:Tab");
		Require(fallback_tab_down == before_tab_key_count + 1 && editor->GetActiveTextEditor() == lua && lua->GetText() == before_tab_key_text && ui_document.ActiveText() == before_tab_key_ass && ui_document.Revision() == before_tab_key_revision, "Lua Tab key phase did not fall through once without changing text or focus");
		io.Run(L"!Type:\t");
		SyntaxRecord("workspace-lua-enter-tab-actual", *lua);
		{
			auto const actual_text = lua->GetText();
			std::ofstream actual("workspace-lua-policy-actual.tsv", std::ios::binary);
			actual << "field\tvalue\ntext_utf16_hex\t";
			constexpr char digits[] = "0123456789ABCDEF";
			for (vl::vint i = 0; i < actual_text.Length(); ++i) {
				auto unit = static_cast<unsigned int>(actual_text[i]);
				if (i) actual << ' ';
				for (int shift = 12; shift >= 0; shift -= 4) actual << digits[(unit >> shift) & 15];
			}
			actual << "\nparagraph_count\t" << lua->GetDocument()->paragraphs.Count()
				   << "\nactive_is_lua\t" << (editor->GetActiveTextEditor() == lua) << '\n';
			Require(static_cast<bool>(actual), "Could not retain the Lua input policy actual fields");
		}
		Require(lua->GetText() == lua_edited + L"\r\n\r\n\t" && lua->GetDocument()->paragraphs.Count() == 9 && editor->GetActiveTextEditor() == lua, "Lua multiline/Tab profile did not retain stock input behavior");
		Pass("WorkspaceEnterShiftEnterAndTabPolicy");
		auto finish = [this, layout = &layout, previous_manager, body, lua, lua_model, short_seed, active_commands, reopen] {
			reopen("syntax-workflow.ass");
			body->SetCaret(TextPos(0, 7), TextPos(0, 5));
			StartWorkspaceWrap(*body, *lua, [this, layout, previous_manager, body, lua, lua_model, short_seed, active_commands] {
				aegisub::gacui::smoke::OwnedKeyIo io(*window);
				auto activate = [this, layout, body, lua](bool use_lua) {
					ShowWorkspaceEditor(use_lua);
					window->ForceCalculateSizeImmediately();
					aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
					auto *target = use_lua ? lua : body;
					Require(window->GetGraphicsHost()->SetFocus(target->GetFocusableComposition()), "Cannot focus the selected persistent workspace editor");
					Require(editor->GetActiveTextEditor() == target, "Actual focused workspace editor differs from the active text owner");
					auto bounds = target->GetBoundsComposition()->GetGlobalBounds();
					auto client = window->GetClientSize();
					Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y, "Visible workspace editor is outside its native client allocation");
				};
				auto reopen = [this, &activate](char const *path) {
					activate(true);
					DrainMainThreadQueue();
					Require(!loader.IsLoading(), "Reopen queue isolation began with an active loader");
					if (ui_document.IsModified()) dialogs->decisions.push_back(agi::InteractionResult::No);
					Open(path);
					PumpCompletion();
					Require(ui_document.Path().filename() == path && !ui_document.CanUndo() && !ui_document.CanRedo() && !ui_document.IsModified(), "Workspace product Open did not complete a clean rebind");
					activate(false);
				};
				auto const lua_rebind_text = lua->GetText();
				auto const lua_rebind_begin = lua->GetCaretBegin(), lua_rebind_end = lua->GetCaretEnd();
				auto const lua_rebind_undo = lua->CanUndo(), lua_rebind_redo = lua->CanRedo(), lua_rebind_dirty = lua->GetModified();
				reopen("style-toggle.ass");
				body->SetCaret(TextPos(0, 10), TextPos(0, 8));
				Require(body->GetSelectionText() == ToGac("🌏"), "Rebound ASS nonBMP UTF16 selection is not exact");
				auto const nonbmp_bookmark = ui_document.TextSelection();
				Require(editor->ReplaceBodySelection("é\nX"), "Rebound ASS replacement was not accepted");
				auto const rebound_expected = std::string(R"({\u1}你好 é\NX\N日本語, café)");
				Require(ui_document.ActiveText() == rebound_expected && FromGac(body->GetText()) == rebound_expected && body->GetCaretEnd() == TextPos(0, 13) && body->GetDocument()->paragraphs.Count() == 1, "Rebound ASS normalized source/offset differs");
				io.Run(L"!KeyPress:Ctrl+Z");
				Require(ui_document.ActiveText() == short_seed && body->GetCaretBegin() == TextPos(0, 10) && body->GetCaretEnd() == TextPos(0, 8) && !ui_document.CanUndo() && !ui_document.IsModified(), "Rebound ASS Undo did not restore the nonBMP reverse selection");
				RequireBookmark(ui_document, nonbmp_bookmark);
				io.Run(L"!KeyPress:Ctrl+Y");
				Require(ui_document.ActiveText() == rebound_expected && !ui_document.CanRedo(), "Rebound ASS Redo lost its normalized source");
				Require(lua->GetText() == lua_rebind_text && lua->GetDocument() == lua_model && lua->GetCaretBegin() == lua_rebind_begin && lua->GetCaretEnd() == lua_rebind_end && lua->CanUndo() == lua_rebind_undo && lua->CanRedo() == lua_rebind_redo && lua->GetModified() == lua_rebind_dirty, "ASS Open/rebind changed the other persistent editor history");
				SyntaxRecord("workspace-ass-final", *body);
				SyntaxRecord("workspace-lua-final", *lua);
				Pass("WorkspaceOpenRebindKeepsBothEditorHistories");

				activate(true);
				auto before_style = body->GetDocument()->SummarizeStyle(TextPos(0, 2), TextPos(0, 3));
				Require(before_style && before_style->color, "ASS final style absent before controller teardown");
				auto const before_color = before_style->color.Value();
				editor.reset();
				if (active_commands) {
					auto const retired_source = ui_document.ActiveText();
					auto const retired_revision = ui_document.Revision(), retired_committed = ui_document.CommittedRevision();
					auto const retired_dirty = ui_document.IsModified(), retired_undo = ui_document.CanUndo(), retired_redo = ui_document.CanRedo();
					auto const retired_bookmark = ui_document.TextSelection();
					auto retired_receipt = [&](char const *stage) {
						SyntaxRecord(stage, *lua);
						std::ofstream out("active-editor-disposed-callbacks.tsv", std::ios::app);
						out << "stage\t" << stage << "\nass_source_utf16_hex\t" << WrapUtf16(ToGac(ui_document.ActiveText())) << "\nass_history\t"
							<< ui_document.Revision() << '\t' << ui_document.CommittedRevision() << '\t' << ui_document.IsModified() << '\t' << ui_document.CanUndo() << '\t' << ui_document.CanRedo() << '\n'
							<< std::flush;
						Require(static_cast<bool>(out), "Could not retain disposed-controller history callbacks");
					};
					Require(lua_rebind_text.Length() > 0 && lua_rebind_text[lua_rebind_text.Length() - 1] == L'P', "Disposed-controller fixture lost its exact native P history step");
					retired_receipt("disposed-lua-before-undo");
					io.Run(L"!KeyPress:Ctrl+Z");
					retired_receipt("disposed-lua-after-undo");
					Require(lua->GetText() == lua_rebind_text.Left(lua_rebind_text.Length() - 1) && lua->GetDocument() == lua_model && lua->CanUndo() && lua->CanRedo() && lua->GetModified(), "Native Lua Undo failed after the controller's history subscriptions were disposed");
					io.Run(L"!KeyPress:Ctrl+Y");
					DrainMainThreadQueue();
					retired_receipt("disposed-lua-after-redo");
					Require(lua->GetText() == lua_rebind_text && lua->GetDocument() == lua_model && lua->GetSelectionText() == L"P" && lua->CanUndo() == lua_rebind_undo && lua->CanRedo() == lua_rebind_redo && lua->GetModified() == lua_rebind_dirty && ui_document.ActiveText() == retired_source && ui_document.Revision() == retired_revision && ui_document.CommittedRevision() == retired_committed && ui_document.IsModified() == retired_dirty && ui_document.CanUndo() == retired_undo && ui_document.CanRedo() == retired_redo, "Disposed text-command callbacks changed an owner during native Lua Undo/Redo");
					RequireBookmark(ui_document, retired_bookmark);
				}
				Require(window->GetGraphicsHost()->GetShortcutKeyManager() == previous_manager, "Workspace controller teardown did not restore the prior host shortcut manager");
				OPT_SET("Colour/Subtitle/Syntax/Tags")->SetColor(agi::Color(0, 90, 170));
				auto after_style = body->GetDocument()->SummarizeStyle(TextPos(0, 2), TextPos(0, 3));
				Require(after_style && after_style->color && after_style->color.Value() == before_color, "Disposed workspace controller retained an option callback");
				io.Run(L"!KeyPress:F12");
				Require(lua->GetText() == lua_rebind_text && ui_document.ActiveText() == rebound_expected, "Post-teardown native key dispatch mutated a retired input owner");
				Pass("WorkspaceCloseReleasesInputCallbacks");
				Require(errors.empty(), "Workspace input workflow reported a runtime error");
				completed = true;
				window->Close();
			});
		};
		if (active_commands)
			StartActiveEditorCommands(layout, std::move(finish));
		else
			finish();
	}
	void WorkspaceAssSemanticsChecks(IGuiShortcutKeyManager *previous_manager) {
		auto *body = editor->GetTextEditor();
		auto *plain = workspace_lua;
		Require(body && plain && body != plain, "ASS semantics requires both persistent public viewer owners");
		auto *const native = window->GetNativeWindow();
		Require(native != nullptr, "ASS semantics requires its existing native window identity");
		auto const *native_mouse_mode = std::getenv("AEGISUB_GACUI_ASS_NATIVE_MOUSE_DIAGNOSTIC");
		bool const native_mouse_diagnostic = native_mouse_mode && std::string_view(native_mouse_mode) == "1";
		auto const deadline = std::chrono::steady_clock::now() + std::chrono::minutes(2);
		auto const previous_locale = std::locale();
		auto restore_locale = agi::make_scope_exit([previous_locale] { std::locale::global(previous_locale); });
		std::ofstream locale_trace("ass-semantics-locale.tsv");
		locale_trace << "phase\tchar_boundary_facet\tlocale_name\n";
		auto record_locale = [&](char const *phase) {
			auto const current_locale = std::locale();
			bool const char_boundary_facet = std::has_facet<boost::locale::boundary::boundary_indexing<char>>(current_locale);
			locale_trace << phase << '\t' << static_cast<int>(char_boundary_facet) << '\t' << current_locale.name() << '\n'
						 << std::flush;
			Require(static_cast<bool>(locale_trace), "Could not retain ASS locale boundary facet evidence");
			return char_boundary_facet;
		};
		record_locale("before");
		std::locale::global(boost::locale::generator().generate(""));
		Require(record_locale("after"), "ASS semantics locale has no character boundary indexing facet");
		aegisub::gacui::smoke::OwnedKeyIo io(*window);
		vl::WString last_input;
		std::ofstream caret_trace("ass-semantics-caret.tsv");
		caret_trace << "check\tinput_utf16_hex\texpected_anchor\texpected_focus\tactual_anchor_row\tactual_anchor_column\tactual_focus_row\tactual_focus_column\tsource_utf16_hex\n";
		int caret_check = 0;
		auto input = [&](vl::WString const& command) {
			Require(std::chrono::steady_clock::now() < deadline, "ASS semantics exceeded its non-resetting scenario deadline");
			last_input = command;
			io.Run(command);
			Require(std::chrono::steady_clock::now() < deadline, "ASS semantics input exceeded the scenario deadline");
		};
		auto activate = [&](bool use_plain) {
			ShowWorkspaceEditor(use_plain);
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			auto *target = use_plain ? plain : body;
			Require(window->GetGraphicsHost()->SetFocus(target->GetFocusableComposition()) && editor->GetActiveTextEditor() == target, "ASS semantics could not activate its actual public input owner");
			auto bounds = target->GetBoundsComposition()->GetGlobalBounds();
			auto client = window->GetClientSize();
			Require(window->GetNativeWindow() == native && bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y, "ASS semantics viewer allocation is not complete inside its original native client");
		};
		auto plain_owner = [&] {
			return std::tuple{plain->GetDocument().Obj(), FromGac(plain->GetText()), plain->GetCaretBegin(), plain->GetCaretEnd(), plain->CanUndo(), plain->CanRedo(), plain->GetModified()};
		};
		auto const fixture_template = ReadBytes("style-toggle.ass");
		auto const fixture_marker = std::string(R"({\u1}你好 🌏\N日本語, café)");
		auto reset = [&](std::string const& source) {
			activate(true);
			DrainMainThreadQueue();
			Require(!loader.IsLoading(), "ASS semantics rebind began with an active loader");
			auto fixture = fixture_template;
			auto location = fixture.find(fixture_marker);
			Require(location != std::string::npos, "ASS semantics fixture marker is absent");
			fixture.replace(location, fixture_marker.size(), source);
			std::ofstream out("ass-semantics.ass", std::ios::binary);
			out << fixture;
			out.close();
			Require(static_cast<bool>(out), "Could not publish the ASS semantics fixture");
			if (ui_document.IsModified()) dialogs->decisions.push_back(agi::InteractionResult::No);
			Open("ass-semantics.ass");
			PumpCompletion();
			activate(false);
			Require(ui_document.ActiveText() == source && FromGac(body->GetText()) == source && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !body->CanUndo() && !body->CanRedo(), "ASS semantics product Open did not establish a clean single-history owner");
		};
		auto caret = [&](int anchor, int focus) {
			auto const actual_anchor = body->GetCaretBegin(), actual_focus = body->GetCaretEnd();
			caret_trace << ++caret_check << '\t' << WrapUtf16(last_input) << '\t' << anchor << '\t' << focus << '\t'
						<< actual_anchor.row << '\t' << actual_anchor.column << '\t' << actual_focus.row << '\t' << actual_focus.column << '\t'
						<< WrapUtf16(body->GetText()) << '\n'
						<< std::flush;
			Require(static_cast<bool>(caret_trace), "Could not retain ASS caret assertion evidence");
			Require(actual_anchor == TextPos(0, anchor) && actual_focus == TextPos(0, focus),
					"ASS semantics native source offsets or selection direction differ at check " + std::to_string(caret_check) +
						"; expected " + std::to_string(anchor) + "," + std::to_string(focus) + "; actual " +
						std::to_string(actual_anchor.row) + ":" + std::to_string(actual_anchor.column) + "," +
						std::to_string(actual_focus.row) + ":" + std::to_string(actual_focus.column));
		};
		std::ofstream grid_trace("ass-semantics-grid.tsv");
		grid_trace << "phase\ttarget_row\talt\thandled\tactive_row\tselected_rows\tsource_utf16_hex\n";
		Require(static_cast<bool>(grid_trace), "Could not open ASS grid setup evidence");
		auto grid_click = [&](char const *phase, int target_row, bool alt = false) {
			GuiItemMouseEventArgs args(editor->GetGrid()->GetBoundsComposition());
			args.itemIndex = target_row;
			args.left = true;
			args.alt = alt;
			editor->GetGrid()->ItemLeftButtonDown.Execute(args);
			grid_trace << phase << '\t' << target_row << '\t' << alt << '\t' << args.handled << '\t' << ui_document.ActiveRow() << '\t';
			auto const& selected = ui_document.SelectedRows();
			for (std::size_t i = 0; i < selected.size(); ++i) {
				if (i) grid_trace << ',';
				grid_trace << selected[i];
			}
			grid_trace << '\t' << WrapUtf16(ToGac(ui_document.ActiveText())) << '\n'
					   << std::flush;
			Require(static_cast<bool>(grid_trace), "Could not retain ASS grid setup evidence");
			Require(args.handled, "ASS grid setup click was not consumed");
		};
		auto record = [&](char const *phase) {
			SyntaxRecord(phase, *body);
			std::ofstream out("ass-semantics-state.tsv", std::ios::app);
			auto bookmark = ui_document.TextSelection();
			out << phase << '\t' << WrapUtf16(ToGac(ui_document.ActiveText())) << '\t' << bookmark.insertion_point << '\t' << bookmark.selection_start << '\t' << bookmark.selection_end << '\t' << editor->HasDraft() << '\t' << WrapUtf16(editor->GetStartEditor()->GetText()) << '\n';
			Require(static_cast<bool>(out), "Could not retain ASS semantics owner evidence");
		};
		std::ofstream("ass-semantics-state.tsv") << "phase\tsource_utf16_hex\tinsertion\tselection_start\tselection_end\ttiming_draft\tstart_utf16_hex\n";
		plain->LoadTextAndClearUndoRedo(ToGac("你😀alpha{\\i1}中\\Ntail"));
		plain->NotifyModificationSaved();
		activate(true);
		input(L"!KeyPress:Ctrl+End");
		input(L"!Type:Q");
		auto const independent_plain = plain_owner();

		auto const navigation = std::string(R"(你😀alpha{\i1}中\Ntail)");
		reset(navigation);
		auto const navigation_revision = ui_document.Revision(), navigation_committed = ui_document.CommittedRevision();
		auto navigation_model = body->GetDocument();
		body->SetCaret(TextPos(0, 20), TextPos(0, 20));
		for (int target : {16, 14, 13, 8, 0}) {
			input(L"!KeyPress:Home");
			caret(target, target);
		}
		for (int target : {8, 13, 14, 16, 20}) {
			input(L"!KeyPress:End");
			caret(target, target);
		}
		body->SetCaret(TextPos(0, 20), TextPos(0, 14));
		input(L"!KeyPress:Shift+Home");
		caret(20, 13);
		input(L"!KeyPress:Shift+End");
		caret(20, 14);
		input(L"!KeyPress:Ctrl+Home");
		caret(0, 0);
		input(L"!KeyPress:Ctrl+End");
		caret(20, 20);
		body->SetCaret(TextPos(0, 14), TextPos(0, 14));
		input(L"!KeyPress:Alt+Home");
		caret(14, 14);
		input(L"!KeyPress:Esc");
		caret(14, 14);
		input(L"!KeyPress:Alt+End");
		caret(14, 14);
		input(L"!KeyPress:Esc");
		caret(14, 14);
		input(L"!KeyPress:Shift+Alt+Home");
		caret(14, 0);
		body->SetCaret(TextPos(0, 14), TextPos(0, 14));
		input(L"!KeyPress:Shift+Alt+End");
		caret(14, 20);
		body->SetCaret(TextPos(0, 14), TextPos(0, 14));
		last_input = L"OSSuper+Home";
		io.RunWithOSSuper(L"!KeyPress:Home");
		caret(14, 14);
		Require(ui_document.ActiveText() == navigation && ui_document.Revision() == navigation_revision && ui_document.CommittedRevision() == navigation_committed && body->GetDocument() == navigation_model && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !body->CanUndo() && !body->CanRedo() && plain_owner() == independent_plain, "Smart navigation changed source, owner or content history");
		record("ass-smart-boundaries");
		activate(true);
		input(L"!KeyPress:Home");
		Require(plain->GetCaretBegin() == TextPos(0, 0) && plain->GetCaretEnd() == TextPos(0, 0), "Plain viewer received ASS smart Home instead of its native paragraph boundary");
		input(L"!KeyPress:End");
		Require(plain->GetCaretEnd() == TextPos(0, 21), "Plain viewer received ASS smart End instead of its native paragraph boundary");
		input(L"!Type:{(");
		Require(FromGac(plain->GetText()) == navigation + "Q{(" && plain->CanUndo() && ui_document.ActiveText() == navigation && ui_document.Revision() == navigation_revision && !ui_document.CanUndo(), "Plain pair input leaked ASS policy or local history into the subtitle owner");
		auto const plain_after_negative = plain_owner();
		Pass("AssSmartBoundaryNavigationUsesSourceOffsets");

		reset(R"(你😀{\i1}Z)");
		body->SetCaret(TextPos(0, 7), TextPos(0, 4));
		editor->GetStartEditor()->SetText(L"invalid block timing draft");
		auto const block_before = ui_document.TextSelection();
		input(L"!KeyPress:Alt+Left");
		Require(ui_document.ActiveText() == R"(你{\i1}😀Z)" && ui_document.CanUndo() && !body->CanUndo(),
				"Alt+Left did not move the ASS block across the Unicode character through global history");
		caret(5, 2);
		Require(editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid block timing draft", "Alt block movement discarded the timing draft");
		input(L"!KeyPress:Alt+Right");
		Require(ui_document.ActiveText() == R"(你😀{\i1}Z)", "Alt+Right did not restore the block position");
		caret(7, 4);
		input(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == R"(你{\i1}😀Z)", "One Undo did not revert exactly one Alt block move");
		caret(5, 2);
		input(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == R"(你😀{\i1}Z)" && !ui_document.CanUndo() && !ui_document.IsModified(), "Two block moves did not return to the saved checkpoint in two Undo steps");
		RequireBookmark(ui_document, block_before);
		activate(true);
		input(L"!KeyPress:Alt+Left");
		input(L"!KeyPress:Esc");
		Require(ui_document.ActiveText() == R"(你😀{\i1}Z)" && !ui_document.CanUndo() && FromGac(plain->GetText()) == navigation + "Q{(", "Alt block movement borrowed the ASS caret from another viewer");
		Pass("AssAltArrowsMoveBlocksWithGlobalHistoryAndBodyFocus");

		reset("A😀中Z");
		grid_click("pair-select-row", 1);
		Require(ui_document.ActiveRow() == 1 && ui_document.SelectedRows() == std::vector<int>{1}, "Pair fixture did not select its independent target row");
		grid_click("pair-activate-row", 0, true);
		activate(false);
		Require(ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{1}, "Pair fixture did not establish an active row outside its selected row");
		body->SetCaret(TextPos(0, 4), TextPos(0, 1));
		auto const wrap_before = ui_document.TextSelection();
		auto const wrap_revision = ui_document.Revision();
		auto *timing = editor->GetStartEditor();
		Require(window->GetGraphicsHost()->SetFocus(timing->GetFocusableComposition()), "Cannot focus the real timing metadata input");
		timing->SetText(L"");
		Require(timing->GetText() == L"" && editor->HasDraft(), "Metadata pair input requires an invalid empty timing draft");
		timing->SelectAll();
		input(L"!Type:(");
		input(L"!Type:{");
		Require(timing->GetText() == L"({" && editor->HasDraft() && ui_document.ActiveText() == "A😀中Z" && ui_document.Revision() == wrap_revision && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo(), "ASS pair policy intercepted metadata input or committed its invalid timing draft");
		timing->SetText(L"invalid ASS timing draft");
		activate(false);
		input(L"!Type:{");
		Require(ui_document.ActiveText() == "A{😀中}Z" && ui_document.Revision() == wrap_revision + 1 && ui_document.CanUndo() && !ui_document.CanRedo() && editor->HasDraft() && editor->GetStartEditor()->GetText() == L"invalid ASS timing draft" && !body->CanUndo() && !body->CanRedo(), "Pair wrapping did not publish exactly one global edit while retaining the timing draft");
		caret(6, 6);
		Require(ui_document.QueryRows(0, 3).rows[1].text == "A{😀中}Z" && ui_document.QueryRows(0, 3).rows[2].text == "Third row" && ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{1}, "Pair replacement failed selected-plus-active ownership or changed an unselected row");
		record("ass-pair-wrap-draft");
		editor->DiscardDraft();
		input(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == "A😀中Z" && !ui_document.CanUndo() && ui_document.CanRedo() && !ui_document.IsModified(), "Pair wrap required multiple Undo operations or crossed the clean boundary");
		caret(4, 1);
		RequireBookmark(ui_document, wrap_before);
		Require(ui_document.QueryRows(0, 3).rows[1].text == "kept comment" && ui_document.SelectedRows() == std::vector<int>{1} && ui_document.ActiveRow() == 0, "One pair Undo did not restore both selected and active source owners");
		input(L"!KeyPress:Ctrl+Y");
		Require(ui_document.ActiveText() == "A{😀中}Z" && !ui_document.CanRedo(), "Pair wrap Redo lost its exact Unicode source");
		caret(6, 6);
		Require(ui_document.QueryRows(0, 3).rows[1].text == "A{😀中}Z" && ui_document.SelectedRows() == std::vector<int>{1}, "Pair Redo restored only the active source instead of its selected owner");
		reset(R"(你😀{\pos}Z)");
		body->SetCaret(TextPos(0, 8), TextPos(0, 8));
		auto const paren_before = ui_document.TextSelection();
		auto const paren_revision = ui_document.Revision();
		input(L"!Type:(");
		Require(ui_document.ActiveText() == R"(你😀{\pos()}Z)" && ui_document.Revision() == paren_revision + 1 && !body->CanUndo(), "Override parenthesis did not become one global pair edit");
		caret(9, 9);
		input(L"!KeyPress:Ctrl+Z");
		Require(ui_document.ActiveText() == R"(你😀{\pos}Z)" && !ui_document.CanUndo() && !ui_document.IsModified(), "Override parenthesis Undo did not restore its exact initial source");
		RequireBookmark(ui_document, paren_before);
		input(L"!KeyPress:Ctrl+Y");
		caret(9, 9);
		auto const skip_revision = ui_document.Revision();
		input(L"!Type:)");
		Require(ui_document.ActiveText() == R"(你😀{\pos()}Z)" && ui_document.Revision() == skip_revision && ui_document.CanUndo() && !ui_document.CanRedo(), "Existing closing parenthesis inserted text or created content history");
		caret(10, 10);
		for (auto const& source : {std::string("你😀{}Z"), std::string(R"(你😀{\pos()}Z)")}) {
			reset(source);
			int const at = source == "你😀{}Z" ? 4 : 9;
			body->SetCaret(TextPos(0, at), TextPos(0, at));
			auto const before = ui_document.TextSelection();
			auto const revision = ui_document.Revision();
			input(L"!KeyPress:Backspace");
			input(vl::WString(L"!Type:") + vl::WString::FromChar(L'\b'));
			Require(ui_document.ActiveText() == (at == 4 ? "你😀Z" : R"(你😀{\pos}Z)") && ui_document.Revision() == revision + 1 && !body->CanUndo() && !body->CanRedo(), "Empty pair Backspace key and char phases did not make exactly one global edit");
			caret(at - 1, at - 1);
			input(L"!KeyPress:Ctrl+Z");
			Require(ui_document.ActiveText() == source && !ui_document.CanUndo() && !ui_document.IsModified(), "Empty pair Backspace consumed more than its own transaction");
			RequireBookmark(ui_document, before);
		}
		reset("你😀{}Z");
		body->SetCaret(TextPos(0, 4), TextPos(0, 4));
		auto const brace_skip_revision = ui_document.Revision();
		input(L"!Type:}");
		caret(5, 5);
		Require(ui_document.ActiveText() == "你😀{}Z" && ui_document.Revision() == brace_skip_revision && !ui_document.IsModified() && !ui_document.CanUndo(), "Closing brace skip created source or history");
		reset("A😀中)Z");
		body->SetCaret(TextPos(0, 4), TextPos(0, 4));
		input(L"!Type:)");
		Require(ui_document.ActiveText() == "A😀中))Z", "Plain body parenthesis incorrectly skipped an existing right symbol");
		input(L"!Type:(");
		Require(ui_document.ActiveText() == "A😀中)()Z" && plain_owner() == plain_after_negative, "Plain body parenthesis auto-closed or pair editing changed the other viewer owner");
		record("ass-pair-negative");
		Pass("AssPairInputUsesOneGlobalHistoryOwner");

		std::ofstream selection_trace("ass-semantics-selection.tsv"), target_trace("ass-semantics-targets.tsv"), mouse_trace("ass-semantics-mouse-events.tsv");
		auto const mouse_state_columns = "\tanchor_row\tanchor_column\tfocus_row\tfocus_column\tselection_utf16_hex\tviewer_source_utf16_hex\tmodel_source_utf16_hex\tactive_row\tline_id\tactive_line\tnative_window\tsame_native_window\tfocused_composition\tfocused_control\n";
		selection_trace << "check\tclick\troute\tinput_utf16_hex\tprefix_utf16_hex\ttarget_column\texpected_utf16_hex" << mouse_state_columns;
		target_trace << "click\troute\tinput_utf16_hex\tprefix_utf16_hex\ttarget_column\tlocal_x\tlocal_y\tdocument_global_x1\tdocument_global_y1\tdocument_global_x2\tdocument_global_y2\tlogical_global_x\tlogical_global_y\tlogical_client_x\tlogical_client_y\tclient_width\tclient_height\tnative_x\tnative_y\troundtrip_x\troundtrip_y\troundtrip_local_x\troundtrip_local_y\troundtrip_caret_row\troundtrip_caret_column\tdocument_composition" << mouse_state_columns;
		mouse_trace << "click\troute\tevent\tphase\tinput_utf16_hex\tprefix_utf16_hex\ttarget_column\tsender\tevent_source\tcomposition_source\thandled\tbutton\tleft\tctrl\tshift\talt\tos_super\tsender_x\tsender_y\tsender_global_x1\tsender_global_y1\tlogical_global_x\tlogical_global_y\tdocument_global_x1\tdocument_global_y1\tdocument_local_x\tdocument_local_y\thit_row\thit_column\tdocument_composition" << mouse_state_columns;
		Require(selection_trace && target_trace && mouse_trace, "Could not open ASS mouse diagnostic evidence");
		int click_check = 0, selection_check = 0, mouse_event_check = 0, last_click_column = -1;
		std::string last_click_prefix;
		char const *last_mouse_route = "official_io";
		Point last_mouse_point;
		NativePoint last_mouse_device;
		struct NativeMouseBoundary {
			HWND handle;
			DWORD process_id, window_thread;
			bool owned, capturing, ctrl, shift, alt, os_super;
		};
		NativeMouseBoundary native_begin{}, native_end{};
		auto read_native_boundary = [&] {
			auto *current_native = window->GetNativeWindow();
			auto *form = current_native ? windows::GetWindowsForm(current_native) : nullptr;
			auto const handle = form ? form->GetWindowHandle() : nullptr;
			DWORD process_id = 0;
			auto const thread_id = handle ? GetWindowThreadProcessId(handle, &process_id) : 0;
			return NativeMouseBoundary{
				.handle = handle, .process_id = process_id, .window_thread = thread_id, .owned = current_native == native && handle && IsWindow(handle) && process_id == GetCurrentProcessId() && thread_id == GetCurrentThreadId(), .capturing = current_native && current_native->IsCapturing(), .ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, .shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0, .alt = (GetKeyState(VK_MENU) & 0x8000) != 0, .os_super = (GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0};
		};
		auto native_boundary_ready = [](NativeMouseBoundary const& state) {
			return state.owned && !state.capturing && !state.ctrl && !state.shift && !state.alt && !state.os_super;
		};
		auto write_mouse_state = [&](std::ostream& out) {
			auto const anchor = body->GetCaretBegin(), focus = body->GetCaretEnd();
			auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
			auto const *line = ui_document.ActiveLine();
			out << '\t' << anchor.row << '\t' << anchor.column << '\t' << focus.row << '\t' << focus.column
				<< '\t' << WrapUtf16(body->GetSelectionText()) << '\t' << WrapUtf16(body->GetText())
				<< '\t' << WrapUtf16(ToGac(ui_document.ActiveText())) << '\t' << ui_document.ActiveRow() << '\t' << (line ? line->Id : -1)
				<< '\t' << static_cast<void const *>(line) << '\t' << static_cast<void const *>(window->GetNativeWindow()) << '\t' << (window->GetNativeWindow() == native)
				<< '\t' << static_cast<void const *>(focused) << '\t' << static_cast<void const *>(focused ? focused->GetRelatedControl() : nullptr) << '\n'
				<< std::flush;
		};
		std::ofstream message_trace("ass-native-mouse-messages.tsv");
		message_trace << "click\tstep\troute\tmessage\tmessage_code\twparam\tlparam\tnative_x\tnative_y\tclient_width\tclient_height\thwnd\tprocess_id\twindow_thread\tresult" << mouse_state_columns;
		Require(static_cast<bool>(message_trace), "Could not open native mouse message evidence");
		auto click = [&](std::string const& prefix, bool double_click = true, bool native_double_click = true) {
			bool const native_messages = double_click && native_double_click;
			int const column = static_cast<int>(ToGac(prefix).Length());
			body->EnsureTextPositionVisible(TextPos(0, column), true);
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			std::vector<GuiGraphicsComposition *> documents;
			std::function<void(GuiGraphicsComposition *)> visit = [&](GuiGraphicsComposition *node) {
				if (node->GetOwnedElement().Cast<elements::GuiDocumentElement>()) documents.push_back(node);
				for (auto *child : node->Children()) visit(child);
			};
			visit(body->GetBoundsComposition());
			Require(documents.size() == 1, "ASS mouse input requires exactly one public document composition");
			Require(window->GetNativeWindow() == native, "ASS mouse input changed native window identity");
			auto bounds = body->GetCaretBounds(TextPos(0, column), true);
			Point local(bounds.x1, (bounds.y1 + bounds.y2) / 2);
			Require(bounds.Height() > 0 && body->CalculateCaretFromPoint(local) == TextPos(0, column), "ASS mouse target failed its exact public caret hit-test round trip");
			auto document = documents.front()->GetGlobalBounds();
			Point point(document.x1 + local.x, document.y1 + local.y);
			auto client = window->GetClientSize();
			Require(point.x >= 0 && point.y >= 0 && point.x < client.x && point.y < client.y, "ASS mouse target is outside its actual native client");
			for (auto *ancestor = documents.front(); ancestor; ancestor = ancestor->GetParent()) {
				auto clip = ancestor->GetGlobalBounds();
				Require(point.x >= clip.x1 && point.y >= clip.y1 && point.x < clip.x2 && point.y < clip.y2, "ASS mouse target is clipped by its actual public ancestor allocation");
			}
			auto const command = (native_messages ? vl::WString(L"NativeMouseMessages:") : double_click ? vl::WString(L"!LeftDbClick:")
																										: vl::WString(L"!LeftClick:")) +
								 vl::itow(point.x) + L"," + vl::itow(point.y);
			++click_check;
			last_click_prefix = prefix;
			last_click_column = column;
			last_mouse_route = native_messages ? "native_messages" : "official_io";
			auto const device = native->Convert(point);
			last_mouse_point = point;
			last_mouse_device = device;
			auto const roundtrip = native->Convert(device);
			Point roundtrip_local(roundtrip.x - document.x1, roundtrip.y - document.y1);
			auto const roundtrip_caret = body->CalculateCaretFromPoint(roundtrip_local);
			target_trace << click_check << '\t' << last_mouse_route << '\t' << WrapUtf16(command) << '\t' << WrapUtf16(ToGac(prefix)) << '\t' << column
						 << '\t' << local.x << '\t' << local.y << '\t' << document.x1 << '\t' << document.y1 << '\t' << document.x2 << '\t' << document.y2
						 << '\t' << point.x << '\t' << point.y << '\t' << point.x << '\t' << point.y << '\t' << client.x << '\t' << client.y
						 << '\t' << device.x.value << '\t' << device.y.value << '\t' << roundtrip.x << '\t' << roundtrip.y << '\t' << roundtrip_local.x << '\t' << roundtrip_local.y
						 << '\t' << roundtrip_caret.row << '\t' << roundtrip_caret.column << '\t' << static_cast<void const *>(documents.front());
			write_mouse_state(target_trace);
			Require(static_cast<bool>(target_trace), "Could not retain ASS native mouse target evidence");
			auto observe = [&](char const *phase, GuiGraphicsComposition *sender, GuiMouseEventArgs const& args) {
				auto const sender_bounds = sender->GetGlobalBounds(), document_bounds = documents.front()->GetGlobalBounds();
				Point global(args.x + sender_bounds.x1, args.y + sender_bounds.y1);
				Point document_local(global.x - document_bounds.x1, global.y - document_bounds.y1);
				auto const hit = body->CalculateCaretFromPoint(document_local);
				mouse_trace << click_check << '\t' << last_mouse_route << '\t' << ++mouse_event_check << '\t' << phase << '\t' << WrapUtf16(last_input) << '\t' << WrapUtf16(ToGac(prefix)) << '\t' << column
							<< '\t' << static_cast<void const *>(sender) << '\t' << static_cast<void const *>(args.eventSource) << '\t' << static_cast<void const *>(args.compositionSource)
							<< '\t' << args.handled << '\t' << static_cast<int>(args.button) << '\t' << args.left << '\t' << args.ctrl << '\t' << args.shift << '\t' << args.alt << '\t' << args.osSuper
							<< '\t' << args.x << '\t' << args.y << '\t' << sender_bounds.x1 << '\t' << sender_bounds.y1 << '\t' << global.x << '\t' << global.y
							<< '\t' << document_bounds.x1 << '\t' << document_bounds.y1 << '\t' << document_local.x << '\t' << document_local.y
							<< '\t' << hit.row << '\t' << hit.column << '\t' << static_cast<void const *>(documents.front());
				write_mouse_state(mouse_trace);
				Require(static_cast<bool>(mouse_trace), "Could not retain ASS routed mouse event evidence");
			};
			auto *window_events = window->GetBoundsComposition()->GetEventReceiver();
			auto *body_events = body->GetBoundsComposition()->GetEventReceiver();
			auto down_handler = window_events->mouseDown.AttachLambda([&](auto *sender, auto& args) { observe("down-after-window-handlers", sender, args); });
			auto detach_down = agi::make_scope_exit([window_events, down_handler] { window_events->mouseDown.Detach(down_handler); });
			auto double_handler = body_events->mouseDoubleClick.AttachLambda([&](auto *sender, auto& args) { observe("double-click-after-body-handlers", sender, args); });
			auto detach_double = agi::make_scope_exit([body_events, double_handler] { body_events->mouseDoubleClick.Detach(double_handler); });
			auto move_handler = window_events->mouseMove.AttachLambda([&](auto *sender, auto& args) { observe("move-after-window-handlers", sender, args); });
			auto detach_move = agi::make_scope_exit([window_events, move_handler] { window_events->mouseMove.Detach(move_handler); });
			auto up_handler = window_events->mouseUp.AttachLambda([&](auto *sender, auto& args) { observe("up-after-window-handlers", sender, args); });
			auto detach_up = agi::make_scope_exit([window_events, up_handler] { window_events->mouseUp.Detach(up_handler); });
			if (!native_messages) {
				input(command);
				return;
			}
			aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
			auto *form = windows::GetWindowsForm(native);
			Require(form != nullptr, "Native mouse diagnostic requires its existing Windows form");
			auto const handle = form->GetWindowHandle();
			DWORD process_id = 0;
			auto const thread_id = GetWindowThreadProcessId(handle, &process_id);
			Require(handle && IsWindow(handle) && process_id == GetCurrentProcessId() && thread_id == GetCurrentThreadId(), "Native mouse diagnostic does not own the current process and UI thread window");
			RECT native_client{};
			Require(GetClientRect(handle, &native_client) && native_client.left == 0 && native_client.top == 0 &&
						device.x.value >= 0 && device.y.value >= 0 && device.x.value < native_client.right && device.y.value < native_client.bottom &&
						device.x.value <= std::numeric_limits<SHORT>::max() && device.y.value <= std::numeric_limits<SHORT>::max(),
					"Native mouse diagnostic point is outside its device client or SHORT message range");
			native_begin = read_native_boundary();
			Require(native_boundary_ready(native_begin) && native_begin.handle == handle && native_begin.process_id == process_id && native_begin.window_thread == thread_id,
					"Native mouse diagnostic began with a different owner, capture or modifier state");
			LPARAM const coordinates = MAKELPARAM(static_cast<WORD>(device.x.value), static_cast<WORD>(device.y.value));
			struct MouseMessage {
				UINT message;
				WPARAM flags;
				wchar_t const *name;
			};
			std::array const messages{
				MouseMessage{.message = WM_MOUSEMOVE, .flags = 0, .name = L"WM_MOUSEMOVE"},
				MouseMessage{.message = WM_LBUTTONDOWN, .flags = MK_LBUTTON, .name = L"WM_LBUTTONDOWN"},
				MouseMessage{.message = WM_LBUTTONUP, .flags = 0, .name = L"WM_LBUTTONUP"},
				MouseMessage{.message = WM_LBUTTONDBLCLK, .flags = MK_LBUTTON, .name = L"WM_LBUTTONDBLCLK"},
				MouseMessage{.message = WM_LBUTTONUP, .flags = 0, .name = L"WM_LBUTTONUP"}};
			int message_step = 0;
			for (auto const& message : messages) {
				Require(std::chrono::steady_clock::now() < deadline, "Native mouse diagnostic exceeded the scenario deadline");
				DWORD current_process = 0;
				Require(window->GetNativeWindow() == native && GetWindowThreadProcessId(handle, &current_process) == thread_id && current_process == process_id,
						"Native mouse diagnostic lost its owned window identity");
				last_input = vl::WString(L"SendMessageW:") + message.name;
				auto const result = SendMessageW(handle, message.message, message.flags, coordinates);
				message_trace << click_check << '\t' << ++message_step << '\t' << last_mouse_route << '\t' << FromGac(vl::WString(message.name)) << '\t' << message.message << '\t' << message.flags << '\t' << coordinates
							  << '\t' << device.x.value << '\t' << device.y.value << '\t' << native_client.right << '\t' << native_client.bottom << '\t' << static_cast<void const *>(handle)
							  << '\t' << process_id << '\t' << thread_id << '\t' << result;
				write_mouse_state(message_trace);
				Require(static_cast<bool>(message_trace), "Could not retain native mouse message evidence");
				Require(std::chrono::steady_clock::now() < deadline, "Native mouse message exceeded the scenario deadline");
			}
			native_end = read_native_boundary();
			if (!native_mouse_diagnostic) {
				Require(native_boundary_ready(native_end) && native_end.handle == handle && native_end.process_id == process_id && native_end.window_thread == thread_id,
						"Native ASS double-click ended with a different owner, capture or modifier state");
			}
		};
		auto record_selection = [&](std::string const& expected) {
			selection_trace << ++selection_check << '\t' << click_check << '\t' << last_mouse_route << '\t' << WrapUtf16(last_input) << '\t' << WrapUtf16(ToGac(last_click_prefix)) << '\t' << last_click_column
							<< '\t' << WrapUtf16(ToGac(expected));
			write_mouse_state(selection_trace);
			Require(static_cast<bool>(selection_trace), "Could not retain ASS selection assertion evidence");
		};
		auto selected = [&](std::string const& expected) {
			record_selection(expected);
			Require(FromGac(body->GetSelectionText()) == expected, "ASS double-click selected a different editing unit");
		};
		auto const tokens = std::string(R"(你😀{\pos(10,20)\move(1,2,3,4)\bord5}Word\N中\n\h)");
		reset(tokens);
		auto const click_revision = ui_document.Revision(), click_committed = ui_document.CommittedRevision();
		if (native_mouse_diagnostic) {
			struct ContrastSnapshot {
				std::string source, viewer_source, selection;
				int row, line_id;
				std::vector<int> selected_rows;
				void const *line, *model, *native_window, *handle, *focused, *focused_control, *active_viewer;
				std::uint64_t revision, committed;
				bool dirty, undo, redo, local_undo, local_redo, local_modified, timing_draft, other_owner_unchanged;
				TextPos anchor, focus;
			};
			auto const contrast_model = body->GetDocument();
			auto const other_owner = plain_owner();
			auto snapshot = [&] {
				auto const *line = ui_document.ActiveLine();
				auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
				auto *current_native = window->GetNativeWindow();
				auto *form = current_native ? windows::GetWindowsForm(current_native) : nullptr;
				return ContrastSnapshot{
					.source = WrapUtf16(ToGac(ui_document.ActiveText())), .viewer_source = WrapUtf16(body->GetText()), .selection = WrapUtf16(body->GetSelectionText()), .row = ui_document.ActiveRow(), .line_id = line ? line->Id : -1, .selected_rows = ui_document.SelectedRows(), .line = line, .model = body->GetDocument().Obj(), .native_window = current_native, .handle = form ? form->GetWindowHandle() : nullptr, .focused = focused, .focused_control = focused ? focused->GetRelatedControl() : nullptr, .active_viewer = editor->GetActiveTextEditor(), .revision = ui_document.Revision(), .committed = ui_document.CommittedRevision(), .dirty = ui_document.IsModified(), .undo = ui_document.CanUndo(), .redo = ui_document.CanRedo(), .local_undo = body->CanUndo(), .local_redo = body->CanRedo(), .local_modified = body->GetModified(), .timing_draft = editor->HasDraft(), .other_owner_unchanged = plain_owner() == other_owner, .anchor = body->GetCaretBegin(), .focus = body->GetCaretEnd()};
			};
			auto const initial = snapshot();
			Require(initial.line && initial.model == contrast_model.Obj() && initial.native_window == native && initial.handle && initial.active_viewer == body &&
						initial.focused == body->GetFocusableComposition() && initial.anchor == TextPos(0, 0) && initial.focus == TextPos(0, 0) &&
						initial.source == WrapUtf16(ToGac(tokens)) && initial.viewer_source == initial.source && !initial.dirty && !initial.undo && !initial.redo &&
						!initial.local_undo && !initial.local_redo && !initial.timing_draft && other_owner == plain_after_negative,
					"Native mouse contrast requires the unchanged clean ASS initial owner and caret");
			auto same_source = [&](ContrastSnapshot const& state) { return state.source == initial.source && state.viewer_source == initial.viewer_source; };
			auto same_line = [&](ContrastSnapshot const& state) { return state.row == initial.row && state.line_id == initial.line_id && state.line == initial.line; };
			auto same_model = [&](ContrastSnapshot const& state) { return state.model == initial.model; };
			auto same_window = [&](ContrastSnapshot const& state) { return state.native_window == initial.native_window && state.handle == initial.handle; };
			auto same_owner = [&](ContrastSnapshot const& state) {
				return state.selected_rows == initial.selected_rows && state.focused == initial.focused && state.focused_control == initial.focused_control &&
					   state.active_viewer == initial.active_viewer && state.timing_draft == initial.timing_draft && state.other_owner_unchanged;
			};
			auto same_history = [&](ContrastSnapshot const& state) {
				return state.revision == initial.revision && state.committed == initial.committed && state.dirty == initial.dirty && state.undo == initial.undo && state.redo == initial.redo &&
					   state.local_undo == initial.local_undo && state.local_redo == initial.local_redo && state.local_modified == initial.local_modified;
			};
			auto unchanged = [&](ContrastSnapshot const& state) {
				return same_source(state) && same_line(state) && same_model(state) && same_window(state) && same_owner(state) && same_history(state);
			};
			auto const prefix = std::string(R"(你😀{\po)");
			click(prefix, true, false);
			record_selection("pos");
			auto const official_io = snapshot();
			auto const io_point = last_mouse_point;
			auto const io_device = last_mouse_device;
			Require(unchanged(official_io), "Official IO contrast changed source, line, model, window, history or an independent owner");
			input(L"!KeyPress:Home");
			body->SetCaret(TextPos(0, 0), TextPos(0, 0));
			auto const native_reset = snapshot();
			Require(unchanged(native_reset) && native_reset.anchor == initial.anchor && native_reset.focus == initial.focus,
					"Native mouse contrast did not restore its exact initial owner and caret without reloading");
			click(prefix, true, true);
			auto const native_messages = snapshot();
			auto const expected = WrapUtf16(ToGac("pos"));
			bool const io_matches_expected = official_io.selection == expected;
			bool const native_matches_expected = native_messages.selection == expected;
			bool const same_target = last_mouse_point == io_point && last_mouse_device == io_device;
			bool const same_native_boundary_owner = native_end.owned && native_end.handle == native_begin.handle &&
													native_end.process_id == native_begin.process_id && native_end.window_thread == native_begin.window_thread;
			std::ofstream contrast_report("ass-native-mouse-contrast.json");
			contrast_report << std::boolalpha;
			auto write_snapshot = [&](char const *name, ContrastSnapshot const& state) {
				contrast_report << "  \"" << name << "\": {\n"
								<< R"(    "source_utf16_hex": ")" << state.source << "\",\n"
								<< R"(    "viewer_source_utf16_hex": ")" << state.viewer_source << "\",\n"
								<< R"(    "selection_utf16_hex": ")" << state.selection << "\",\n"
								<< "    \"active_row\": " << state.row << ",\n    \"line_id\": " << state.line_id << ",\n"
								<< R"(    "line_pointer": ")" << state.line << "\",\n    \"model_pointer\": \"" << state.model << "\",\n"
								<< R"(    "native_window_pointer": ")" << state.native_window << "\",\n    \"native_handle\": \"" << state.handle << "\",\n"
								<< R"(    "focused_composition_pointer": ")" << state.focused << "\",\n    \"focused_control_pointer\": \"" << state.focused_control << "\",\n"
								<< R"(    "active_viewer_pointer": ")" << state.active_viewer << "\",\n    \"selected_rows\": [";
				for (std::size_t i = 0; i < state.selected_rows.size(); ++i) {
					if (i) contrast_report << ',';
					contrast_report << state.selected_rows[i];
				}
				contrast_report << "],\n    \"revision\": " << state.revision << ",\n    \"committed_revision\": " << state.committed
								<< ",\n    \"document_dirty\": " << state.dirty << ",\n    \"document_can_undo\": " << state.undo << ",\n    \"document_can_redo\": " << state.redo
								<< ",\n    \"viewer_can_undo\": " << state.local_undo << ",\n    \"viewer_can_redo\": " << state.local_redo << ",\n    \"viewer_modified\": " << state.local_modified
								<< ",\n    \"timing_draft\": " << state.timing_draft << ",\n    \"other_owner_unchanged\": " << state.other_owner_unchanged
								<< ",\n    \"anchor\": [" << state.anchor.row << ',' << state.anchor.column << "],\n    \"focus\": [" << state.focus.row << ',' << state.focus.column << "]\n  }";
			};
			auto write_native_boundary = [&](char const *name, NativeMouseBoundary const& state) {
				contrast_report << "  \"" << name << "\": {\n    \"hwnd\": \"" << static_cast<void const *>(state.handle)
								<< "\",\n    \"process_id\": " << state.process_id << ",\n    \"window_thread\": " << state.window_thread
								<< ",\n    \"owned\": " << state.owned << ",\n    \"capturing\": " << state.capturing
								<< ",\n    \"ctrl\": " << state.ctrl << ",\n    \"shift\": " << state.shift << ",\n    \"alt\": " << state.alt << ",\n    \"os_super\": " << state.os_super << "\n  }";
			};
			contrast_report << "{\n  \"case_id\": \"AssNativeMouseContrastRecordsIoAndNativeOutcomes\",\n"
							<< "  \"diagnostic_status\": \"observed\",\n  \"acceptance_status\": \"not_run\",\n  \"physical_mouse_acceptance\": false,\n"
							<< R"(  "expected_utf16_hex": ")" << expected << "\",\n  \"io_actual_utf16_hex\": \"" << official_io.selection << "\",\n"
							<< R"(  "native_actual_utf16_hex": ")" << native_messages.selection << "\",\n  \"io_matches_expected\": " << io_matches_expected
							<< ",\n  \"native_matches_expected\": " << native_matches_expected
							<< ",\n  \"same_source\": " << (same_source(official_io) && same_source(native_reset) && same_source(native_messages))
							<< ",\n  \"same_line\": " << (same_line(official_io) && same_line(native_reset) && same_line(native_messages))
							<< ",\n  \"same_model\": " << (same_model(official_io) && same_model(native_reset) && same_model(native_messages))
							<< ",\n  \"same_window\": " << (same_window(official_io) && same_window(native_reset) && same_window(native_messages) && same_native_boundary_owner)
							<< ",\n  \"same_owner\": " << (same_owner(official_io) && same_owner(native_reset) && same_owner(native_messages))
							<< ",\n  \"same_history\": " << (same_history(official_io) && same_history(native_reset) && same_history(native_messages))
							<< ",\n  \"same_target\": " << same_target
							<< ",\n  \"io_target_logical\": [" << io_point.x << ',' << io_point.y << "],\n  \"io_target_native\": [" << io_device.x.value << ',' << io_device.y.value
							<< "],\n  \"native_target_logical\": [" << last_mouse_point.x << ',' << last_mouse_point.y << "],\n  \"native_target_native\": [" << last_mouse_device.x.value << ',' << last_mouse_device.y.value << "],\n";
			write_snapshot("initial", initial);
			contrast_report << ",\n";
			write_snapshot("official_io", official_io);
			contrast_report << ",\n";
			write_snapshot("native_reset", native_reset);
			contrast_report << ",\n";
			write_snapshot("native_messages", native_messages);
			contrast_report << ",\n";
			write_native_boundary("native_boundary_before", native_begin);
			contrast_report << ",\n";
			write_native_boundary("native_boundary_after", native_end);
			contrast_report << "\n}\n"
							<< std::flush;
			Require(static_cast<bool>(contrast_report), "Could not retain the complete native mouse contrast before its strict assertions");
			Require(native_boundary_ready(native_end) && same_native_boundary_owner, "Native mouse diagnostic ended with a different owner, capture or modifier state");
			selected("pos");
			caret(5, 8);
			Require(unchanged(native_messages) && same_target && errors.empty(), "Native mouse contrast changed its exact source, target, history or owners");
			Pass("AssNativeMouseContrastRecordsIoAndNativeOutcomes");
			completed = true;
			window->Close();
			return;
		}
		click(R"(你😀{\po)");
		selected("pos");
		click(R"(你😀{\po)");
		selected(R"(\pos(10,20))");
		click(R"(你😀{\pos(10,20)\mo)");
		selected("move");
		click(R"(你😀{\pos(10,20)\mo)");
		selected(R"(\move(1,2,3,4))");
		click(R"(你😀{\pos(1)");
		selected("10");
		click(R"(你😀{\pos(10,20)\move(1,2,3,4)\bo)");
		selected(R"(\bord5)");
		click(R"(你😀{\pos(10,20)\move(1,2,3,4)\bo)");
		selected(R"(\bord5)");
		click(R"(你😀{\pos(10,20)\move(1,2,3,4)\bord5}Wo)");
		selected("Word");
		for (auto const& [prefix, expected] : {
				 std::pair{std::string(R"(你😀{\pos(10,20)\move(1,2,3,4)\bord5}Word\)"), std::string(R"(\N)")},
				 std::pair{std::string(R"(你😀{\pos(10,20)\move(1,2,3,4)\bord5}Word\N中\)"), std::string(R"(\n)")},
				 std::pair{std::string(R"(你😀{\pos(10,20)\move(1,2,3,4)\bord5}Word\N中\n\)"), std::string(R"(\h)")}}) {
			click(prefix);
			selected(expected);
		}
		Require(ui_document.ActiveText() == tokens && ui_document.Revision() == click_revision && ui_document.CommittedRevision() == click_committed && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && !body->CanUndo() && !body->CanRedo() && plain_owner() == plain_after_negative, "ASS double-click mutated source or either history owner");
		record("ass-double-click-units");
		Pass("AssDoubleClickSelectsEditingUnits");

		click(R"(你😀{\po)");
		selected("pos");
		click(R"(你😀{\pos(10,20)\move(1,2,3,4)\bord5}Wo)", false);
		click(R"(你😀{\po)");
		selected("pos");
		input(L"!KeyPress:Home");
		click(R"(你😀{\po)");
		selected("pos");
		activate(true);
		activate(false);
		click(R"(你😀{\po)");
		selected("pos");
		input(L"!Type:pos");
		click(R"(你😀{\po)");
		selected("pos");
		reset(tokens);
		click(R"(你😀{\po)");
		selected("pos");
		grid_click("rebind-other-row", 1);
		Require(ui_document.ActiveRow() == 1 && ui_document.ActiveText() == "kept comment", "ASS policy lifecycle did not switch to the other real subtitle row");
		grid_click("rebind-source-row", 0);
		Require(ui_document.ActiveRow() == 0 && ui_document.SelectedRows() == std::vector<int>{0} && ui_document.ActiveText() == tokens, "ASS policy lifecycle did not return to the exact source row");
		activate(false);
		click(R"(你😀{\po)");
		selected("pos");
		reset(tokens);
		click(R"(你😀{\po)");
		selected("pos");
		Open("ass-semantics.ass");
		PumpCompletion();
		Require(ui_document.ActiveText() == tokens && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo(), "Same-source Open failed to rebind a clean ASS owner");
		click(R"(你😀{\po)");
		selected("pos");
		auto const retired_text = ui_document.ActiveText();
		auto const retired_revision = ui_document.Revision(), retired_committed = ui_document.CommittedRevision();
		auto const retired_bookmark = ui_document.TextSelection();
		editor.reset();
		Require(window->GetGraphicsHost()->GetShortcutKeyManager() == previous_manager, "ASS policy retirement did not restore the prior public shortcut manager");
		click(R"(你😀{\po)");
		input(L"!KeyPress:Home");
		input(L"!Type:{");
		Require(ui_document.ActiveText() == retired_text && ui_document.Revision() == retired_revision && ui_document.CommittedRevision() == retired_committed && !ui_document.IsModified() && !ui_document.CanUndo() && !ui_document.CanRedo() && plain_owner() == plain_after_negative, "Retired ASS policy callbacks changed a document or the other text owner");
		RequireBookmark(ui_document, retired_bookmark);
		Pass("AssPolicyRebindAndRetirementKeepOwnersIsolated");
		Require(errors.empty(), "ASS semantics workflow reported a runtime error");
		completed = true;
		window->Close();
	}
	void RunSharedEditorIntegration() {
		auto defaults = ReadBytes("syntax-default-config.json");
		auto *previous_options = config::opt;
		auto *previous_paths = config::path;
		auto *previous_log = agi::log::log;
		agi::log::LogSink log;
		agi::log::log = &log;
		auto restore_log = agi::make_scope_exit([&] { agi::log::log = previous_log; });
		agi::Options options("syntax-workflow-config.json", {defaults.data(), defaults.size()}, agi::Options::FLUSH_SKIP);
		agi::Path paths;
		config::opt = &options;
		config::path = &paths;
		paths.SetToken("?user", std::filesystem::current_path());
		paths.SetToken("?data", std::filesystem::current_path());
		auto restore = agi::make_scope_exit([&] { editor.reset(); config::opt = previous_options; config::path = previous_paths; });
		OPT_SET("App/Auto/Backup")->SetBool(false);
		OPT_SET("App/Auto/Save")->SetBool(false);
		WriteStyleOverrideFixture();
		auto fixture = ReadBytes("style-toggle.ass");
		auto const original = std::string(R"({\u1}你好 🌏\N日本語, café)");
		std::string source = original;
		for (int i = 0; i < 16; ++i) source += " soft wrap 中英 Unicode é 😀";
		auto location = fixture.find(original);
		Require(location != std::string::npos, "ASS workflow source marker absent");
		fixture.replace(location, original.size(), source);
		{
			std::ofstream out("syntax-workflow.ass", std::ios::binary);
			out << fixture;
			Require(static_cast<bool>(out), "Could not create the product workflow fixture");
		}
		ui_document.Load("syntax-workflow.ass");
		agi::dispatch::Init([this](agi::dispatch::Thunk task) { { std::scoped_lock lock(pending_mutex); pending.push_back(std::move(task)); } pending_cv.notify_one(); }, [this] { return std::this_thread::get_id() == gui_thread; });
		dispatch_initialized = true;
		ui_timers = aegisub::gacui::CreateUiTimerHost([this](std::exception_ptr const& error) { ReportError(error); });
		InstallUiTimerHost(ui_timers);
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		window->SetText(L"AegisubGac ASS history syntax workflow");
		window->SetClientSize(Size(960, 640));
		auto *layout = new aegisub::gacui::WorkspaceLayout;
		Require(window->AddChild(layout), "Cannot mount the real XML workspace");
		layout->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		layout->SetMediaVisible(false, false);
		auto *previous_manager = window->GetGraphicsHost()->GetShortcutKeyManager();
		auto mounts = layout->GetEditorMounts();
		auto *body_parent = mounts.panel.body->GetBoundsComposition()->GetParent();
		auto ass_host_owner = std::make_unique<GuiControl>(theme::ThemeName::CustomControl);
		workspace_ass_host = ass_host_owner.get();
		workspace_ass_host->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		Require(body_parent && body_parent->AddChild(workspace_ass_host->GetBoundsComposition()), "Cannot mount the fixture ASS visibility owner");
		ass_host_owner.release();
		Require(body_parent->RemoveChild(mounts.panel.body->GetBoundsComposition()), "Cannot transfer the XML ASS body to its fixture visibility owner");
		std::unique_ptr<GuiDocumentViewer> transferred_body(mounts.panel.body);
		Require(workspace_ass_host->AddChild(transferred_body.get()), "Cannot mount the XML ASS body in its fixture visibility owner");
		transferred_body.release();
		auto lua_owner = std::make_unique<GuiDocumentViewer>(theme::ThemeName::DocumentViewer,
															 GuiDocumentConfig{.pasteAsPlainText = true, .wrapLine = true, .paragraphMode = GuiDocumentParagraphMode::Multiline, .paragraphPadding = false, .doubleLineBreaksBetweenParagraph = false, .paragraphRecycle = true});
		workspace_lua = lua_owner.get();
		workspace_lua->SetEditMode(GuiDocumentEditMode::Editable);
		workspace_lua->SetAcceptTabInput(true);
		auto lua_host_owner = std::make_unique<GuiControl>(theme::ThemeName::CustomControl);
		workspace_lua_host = lua_host_owner.get();
		workspace_lua_host->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		workspace_lua_host->SetVisible(false);
		Require(body_parent && body_parent->AddChild(workspace_lua_host->GetBoundsComposition()), "Cannot mount the fixture multiline host in the product body allocation");
		lua_host_owner.release();
		Require(workspace_lua_host->AddChild(workspace_lua), "Cannot mount the fixture multiline viewer");
		lua_owner.release();
		Require(mounts.panel.body->GetParent() == workspace_ass_host && !workspace_ass_host->GetFocusableComposition() && workspace_lua->GetParent() == workspace_lua_host && !workspace_lua_host->GetFocusableComposition() && !workspace_lua->QueryTypedService<IGuiTabAction>()->IsTabEnabled(), "Hidden fixture owner did not close the stock control Tab-eligibility gate");
		workspace_lua->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		mounts.additional_text_editors.push_back(workspace_lua);
		editor = std::make_unique<aegisub::gacui::EditorWindow>(*window, ui_document, loader, dialogs, dialogs, [this](std::exception_ptr const& error) { ReportError(error); }, layout->GetEditorMount(), std::make_shared<aegisub::gacui::smoke::MemoryRowClipboard>(), std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Default":{"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]},"Subtitle Grid":{"subtitle/select/all":["Ctrl-A"]},"Subtitle Edit Box":{"grid/line/next/create":["Enter","KP_Enter"]}})"), std::shared_ptr<agi::BackgroundRunnerFactory>{}, mounts);
		std::ofstream("syntax-workflow-state.tsv") << "phase\tutf16\tanchor_row\tanchor_col\tfocus_row\tfocus_col\tlocal_undo\tlocal_redo\tlocal_dirty\tdoc_revision\tcommitted_revision\tdoc_dirty\tdoc_undo\tdoc_redo\n";
		std::ofstream("workspace-tab-state.tsv") << "phase\texpected_body_utf16_hex\tactual_body_utf16_hex\tmodel_body_utf16_hex\tbody_text_matches_reference\tdoc_dirty\tdoc_revision\tcommitted_revision\tfocused_composition\tfocused_control\tfocused_role\tactive_viewer\tactive_role\tactive_is_not_ass\tass_focusable\tlua_focusable\tass_owner_visible\tfixture_owner_visible\tlua_eventually_visible\tlua_utf16_hex\n";
		std::ofstream("workspace-tab-controls.tsv") << "phase\torder_contract\ttree_preorder\tcontrol_path\tcontrol\trole\tparent_control\ttext_utf16_hex\ttab_service_present\ttab_priority\ttab_available\ttab_enabled\taccept_tab\tcontrol_visible\tcontrol_enabled\tfocusable\teventually_visible\n";
		auto fail_shared_workflow = [&](std::string detail) {
			ui_failure = std::move(detail);
			report << "FAIL " << ui_failure << '\n'
				   << std::flush;
			if (editor) {
				dialogs->decisions.push_back(agi::InteractionResult::No);
				if (auto *preferences = editor->GetPreferencesDialog(); preferences && preferences->IsOpen()) {
					auto const handle = windows::GetWindowsForm(preferences->GetWindow()->GetNativeWindow())->GetWindowHandle();
					DWORD pid = 0;
					Require(IsWindow(handle) && GetWindowThreadProcessId(handle, &pid) == GetCurrentThreadId() && pid == GetCurrentProcessId() &&
								GetWindow(handle, GW_OWNER) == windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(),
							"Failed Preferences cleanup lost its owned modal");
					// A disabled owner cannot close until its modal completes the native close transaction.
					SendMessageW(handle, WM_CLOSE, 0, 0);
				}
			}
			window->Close();
		};
		GetApplication()->DelayExecuteInMainThread([&, layout, previous_manager] {
			try {
				window->ForceCalculateSizeImmediately();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
				if (auto mode = std::getenv("AEGISUB_GACUI_TEXT_DRAG"); mode && std::string_view(mode) == "1") {
					aegisub::gacui::smoke::RunBodyTextDragGate(*window, report);
					Require(errors.empty(), "Same-control text drag reported a root runtime error");
					editor.reset();
					completed = true;
					window->Close();
				}
				else if (auto mode = std::getenv("AEGISUB_GACUI_COLOR_SWATCHES_ONLY"); mode && std::string_view(mode) == "1") {
					BodyColorSwatchesRenderAndEditWithoutTextDecoration();
					Require(errors.empty(), "Colour swatch workflow reported a runtime error");
					editor.reset();
					completed = true;
					window->Close();
				}
				else if (auto mode = std::getenv("AEGISUB_GACUI_ASS_APPEARANCE_ONLY"); mode && std::string_view(mode) == "1") {
					AssSyntaxBoldOptionsPreserveDraftsAndHistory();
					dialogs->decisions.push_back(agi::InteractionResult::No);
					AssMatchedBracketsTrackCaretAndRebindWithoutHistory();
					Require(dialogs->decisions.empty(), "Appearance fixture did not consume its explicit discard decision");
					Require(errors.empty(), "ASS appearance workflow reported a runtime error");
					editor.reset();
					completed = true;
					window->Close();
				}
				else if (auto mode = std::getenv("AEGISUB_GACUI_ENDPOINT_STYLE_ONLY"); mode && std::string_view(mode) == "1") {
					AssEndpointOptionRefreshPreservesDraftsAndHistory();
					Require(errors.empty(), "Endpoint style workflow reported a runtime error");
					editor.reset();
					completed = true;
					window->Close();
				}
				else if (auto mode = std::getenv("AEGISUB_GACUI_ACTOR_EFFECT_ONLY"); mode && std::string_view(mode) == "1") {
					EditorActorEffectChoicesTrackWholeDocumentAndHistory();
					EditorActorEffectChoicesPreserveDraftSelectionAndRebind();
					Require(errors.empty(), "Metadata choices workflow reported a runtime error");
					editor.reset();
					completed = true;
					window->Close();
				}
				else if (auto mode = std::getenv("AEGISUB_GACUI_ASS_SEMANTICS_ONLY"); mode && std::string_view(mode) == "1")
					WorkspaceAssSemanticsChecks(previous_manager);
				else {
					IntegratedAssViewerSyntaxDraftAndSelectionNavigation();
					WorkspaceInputBoundaryChecks(*layout, previous_manager, true);
				}
			}
			catch (std::exception const& error) {
				fail_shared_workflow(error.what());
			}
			catch (agi::Exception const& error) {
				fail_shared_workflow(error.GetMessage());
			}
		},
												   100);
		auto cancel_wrap = agi::make_scope_exit([this] { CancelActiveMenu(); CancelWorkspaceWrap(); });
		GetApplication()->Run(window.get());
		CancelActiveMenu();
		CancelWorkspaceWrap();
		Require(ui_failure.empty(), ui_failure);
		Require(completed, "Workspace input boundary checks did not complete");
	}

	void RunEditorWindow() {
		WriteFixture("ui.ass");
		WriteViewportFixture();
		ui_document.Load("viewport.ass");
		agi::dispatch::Init([this](agi::dispatch::Thunk task) {
			{
				std::scoped_lock lock(pending_mutex);
				pending.push_back(std::move(task));
			}
			pending_cv.notify_one(); }, [this] { return std::this_thread::get_id() == gui_thread; });
		dispatch_initialized = true;
		WorkerChoiceFailuresAndQueuedCancellationSettleWithoutUi();
		MatroskaLoaderAcceptedExtractionCancellationNeverPublishes();
		CharsetLoaderPromptUsesOwnedCompleteChoicesAndOneSelectedEncoding();
		CharsetSelectedTxtLoaderOwnsSeedAndRejectsInvalidSelectionContracts();
		CharsetChoiceDialogTranslatesPromptButPreservesEncodingLabels();
		ui_timers = aegisub::gacui::CreateUiTimerHost([this](std::exception_ptr const& error) { ReportError(error); });
		InstallUiTimerHost(ui_timers);
		window = std::make_unique<GuiWindow>(vl::presentation::theme::ThemeName::Window);
		window->SetText(L"AegisubGac editor smoke");
		window->SetClientSize(Size(960, 640));
		editor = std::make_unique<aegisub::gacui::EditorWindow>(*window, ui_document, loader, dialogs, dialogs, [this](std::exception_ptr const& error) { ReportError(error); }, nullptr, std::make_shared<aegisub::gacui::smoke::MemoryRowClipboard>(), std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Default":{"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]},"Subtitle Grid":{"subtitle/select/all":["Ctrl-A"]},"Subtitle Edit Box":{"grid/line/next/create":["Enter","KP_Enter"]},"GacUI":{"gacui/edit/apply":["Ctrl-Enter"]}})"));
		GetApplication()->DelayExecuteInMainThread([this] {
			try {
				AssSyntaxProjectionPreservesNativeHistoryAndUnicodeRanges();
				EditorRefreshesRealizedCells();
				EditorControlsRoundTrip();
				EditorMultilineReverseBookmark();
				EditorAudioTimingGestures();
				EditorDraftAndLoadGuards();
				EditorSaveAndCloseGuards();
				EditorRecentOpenPathUsesGuardedAdoptionAndAcceptedMru();
				EditorTtxtIntakePreservesGuardedOwnerUntilAdoption();
				EditorTxtOptionsCancelAndAcceptPreserveOwnerUntilAdoption();
				EditorMicroDvdChoicesPreserveOwnerAndCancelWaitingWorker();
				EditorMatroskaChoicesPreserveOwnerUntilExtractionAdoption();
				EditorCharsetCommandPickerCancelDoesNotLoad();
				EditorExplicitTxtCharsetPrecedesOptionsAndWorker();
				EditorExplicitSubCharsetPrecedesOwnedFpsAndHeaderImport();
				EditorDroppedPathsChooseBeforeGuardAndRetainOwner();
				EditorDroppedPathsFormatChoicesUseSharedOwnedPolicies();
				EditorInputRequestCompletionAndSecondaryOwnership();
				EditorAutosaveCommandOpensOwnedRecoveryWithoutFilenamePicker();
				EditorRecoveryCatalogSelectionAndGuardedFormatHandoffs();
				EditorActorEffectChoicesTrackWholeDocumentAndHistory();
				EditorActorEffectChoicesPreserveDraftSelectionAndRebind();
				EditorMetadataControlsProjectEditAndUndoActiveRow();
				EditorStyleToggleButtonsEditSelectionAndUndo();
				EditorNumericFieldsStepWithArrowKeys();
				EditorNumericTypingCommitsSelectedMetadataWithoutReprojectingDrafts();
				EditorDurationFieldMovesEachSelectedRowEnd();
				EditorShowOriginalRowEditsAndRestoresTheInitialText();
				EditorNextLineButtonCommitsDraftAndAdvances();
				EditorStructuralCommandsRespectSelectionDraftAndTextInput();
				EditorCursorSplitModesTrackVideoReadinessAndNativeSelection();
				EditorCursorSplitRefusesTimingDraftsAndIncompleteUnicode();
				EditorCursorSplitPreservesPendingMetadataUntilExplicitCommit();
				EditorFrameSplitRoutesUseSelectedSourcesAndRestoreNativeHistory();
				EditorFrameSplitGuardsPendingInputAndAcceptsFrameEndpoints();
				EditorFrameSplitRequiresPresentedFrameBeforeMutation();
				EditorVideoTimeInsertRoutesUsePresentedVfrStartAndNativeHistory();
				EditorVideoTimeInsertGuardsPreserveDraftsSourceAndHistory();
				EditorKaraokeSplitReplacesSelectedSourcesAndRestoresNativeHistory();
				EditorKaraokeSplitGuardsDraftsAndKeepsNoOpHistory();
				EditorEnterInBodyCreatesAndAdvances();
				AssSyntaxProjectionPreservesDocumentAndRendersColors();
				EditorColorButtonAppliesThroughThePicker();
				if (picker_pending)
					return;
				completed = true;
				window->Close();
			}
			catch (std::exception const& error) {
				ui_failure = error.what();
				report << "FAIL " << ui_failure << '\n'
					   << std::flush;
				dialogs->decisions.push_back(agi::InteractionResult::No);
				window->Close();
			}
			catch (agi::Exception const& error) {
				ui_failure = error.GetMessage();
				report << "FAIL " << ui_failure << '\n'
					   << std::flush;
				dialogs->decisions.push_back(agi::InteractionResult::No);
				window->Close();
			}
		},
												   100);
		GetApplication()->Run(window.get());
		Require(ui_failure.empty(), ui_failure);
		Require(completed, "The editor window closed before its checks finished");
	}

	public:
	~EditorSmoke() {
		loader.CancelAndWait();
		editor.reset();
		window.reset();
		if (ui_timers) {
			ResetUiTimerHost();
			ui_timers.reset();
		}
		if (dispatch_initialized) {
			agi::dispatch::Shutdown();
		}
	}

	void Run() {
		Require(static_cast<bool>(report), "Could not create the editor smoke report");
		if (auto mode = std::getenv("AEGISUB_GACUI_COLOR_TARGET_MODEL_ONLY"); mode && std::string_view(mode) == "1") {
			aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
			auto const windows_before = GetApplication()->GetWindows().Count();
			ModelColorTargetPreservesSelectionAlphaAndHistory();
			Require(GetApplication()->GetWindows().Count() == windows_before, "Colour model checks created a GUI window");
			report << "STATUS passed\n"
				   << std::flush;
			return;
		}
		auto const semantics_mode = std::getenv("AEGISUB_GACUI_ASS_SEMANTICS_ONLY");
		auto const metadata_mode = std::getenv("AEGISUB_GACUI_ACTOR_EFFECT_ONLY");
		auto const endpoint_mode = std::getenv("AEGISUB_GACUI_ENDPOINT_STYLE_ONLY");
		auto const appearance_mode = std::getenv("AEGISUB_GACUI_ASS_APPEARANCE_ONLY");
		auto const swatch_mode = std::getenv("AEGISUB_GACUI_COLOR_SWATCHES_ONLY");
		auto const drag_mode = std::getenv("AEGISUB_GACUI_TEXT_DRAG");
		if (auto mode = std::getenv("AEGISUB_GACUI_ACTIVE_EDITOR_COMMANDS_ONLY"); (mode && std::string_view(mode) == "1") || (semantics_mode && std::string_view(semantics_mode) == "1") || (metadata_mode && std::string_view(metadata_mode) == "1") || (endpoint_mode && std::string_view(endpoint_mode) == "1") || (appearance_mode && std::string_view(appearance_mode) == "1") || (swatch_mode && std::string_view(swatch_mode) == "1") || (drag_mode && std::string_view(drag_mode) == "1")) {
			RunSharedEditorIntegration();
			report << "STATUS passed\n"
				   << std::flush;
			return;
		}
		ModelEditsAndBookmarks();
		SavedMetadataAndFailureInvariants();
		BranchingAndExternalChanges();
		ModelLineBreaksAndEmptyDocument();
		ModelSsaRequiresAssSaveAs();
		ModelTtxtVersionsDecodeXmlAndRequireExplicitAssSaveAs();
		ModelTxtImportRequiresExplicitAssSaveAs();
		ModelTxtSnapshotOwnsDefaultsAndCatalogAcrossReaderReuse();
		ModelMicroDvdHeaderImportRequiresExplicitAssSaveAs();
		ModelMicroDvdFpsChoicesCancellationAndSubDiscrimination();
		ModelMicroDvdSnapshotOwnsResolutionCatalogAndVideoVfr();
		ModelMatroskaEmbeddedAssRequiresExplicitAssSaveAs();
		ModelMatroskaTrackChoicesAndSingletonAliases();
		ModelMatroskaCancelledInvalidAndUnreadableInputsPreserveOwner();
		ModelMatroskaUtf8SnapshotOwnsCatalogAcrossChoiceAndReuse();
		ModelCharsetExplicitDecodeAndConversionPreserveLiteralContent();
		ModelColorOverrideWritesColorAlphaAndCaret();
		RunEditorWindow();
		report << "STATUS passed\n"
			   << std::flush;
	}
};

}

void GuiMain() {
	try {
		auto shutdown = agi::make_scope_exit([] { font_family_catalog_cache::Shutdown(); });
		vl::presentation::FakeClipboardService clipboard;
		vl::presentation::GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto restore_clipboard = agi::make_scope_exit([&] { vl::presentation::GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(vl::presentation::GetCurrentController()->ClipboardService() == &clipboard, "Editor smoke clipboard substitution was not installed");
		EditorSmoke smoke;
		smoke.Run();
	}
	catch (agi::Exception const& error) {
		std::ofstream("editor-result.txt", std::ios::app) << "STATUS failed\n"
														  << error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::ofstream("editor-result.txt", std::ios::app) << "STATUS failed\n"
														  << error.what() << '\n';
	}
	catch (...) {
		std::ofstream("editor-result.txt", std::ios::app) << "STATUS failed\nUnexpected non-standard editor smoke exception\n";
	}
}
