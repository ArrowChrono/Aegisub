// Copyright (c) 2011, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#include <libaegisub/fs.h>
#include <libaegisub/json.h>
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <main.h>
#include <util.h>

#include "../../src/audio_playback_section.h"

#include <fstream>
#include <sstream>

static const char default_opt[] = "{\"Valid\" : \"This is valid\"}";
static const char all_types[] = R"raw({
	"Integer" : 0,
	"Double" : 0.1,
	"String" : "",
	"Color" : "rgb(0, 0, 0)",
	"Boolean" : false,
	"Array" : {
		"Integer" : [{ "int" : 0 }, {"int" : 0}],
		"Double" : [{ "double" : 0.1 }, {"double" : 0.1}],
		"String" : [{ "string" : "" }, {"string" : ""}],
		"Color" : [{ "color" : "rgb(0,0,0)" }, {"color" : "rgb(0,0,0)"}],
		"Boolean" : [{ "bool" : false }, {"bool" : false}]
	}
})raw";

class lagi_option : public libagi {
protected:
	std::string conf_ok;

	void SetUp() override {
		conf_ok = "data/options/string.json";
	}
};

TEST_F(lagi_option, shipped_defaults) {
	namespace playback = aegisub::audio_playback_section;
	for (auto file : util::default_configs) {
		SCOPED_TRACE(file);
		auto const json = util::read_default_config(file);
		agi::Options options("", {json.data(), json.size()}, agi::Options::FLUSH_SKIP);
		EXPECT_TRUE(options.Get("App/Auto/Reload External Changes")->GetBool());
		EXPECT_FALSE(options.Get("Tool/Align to Video/Round Fade Times")->GetBool());
		EXPECT_EQ(1, options.Get("Subtitle/Edit Box/Margin Spin Step")->GetInt());
		for (auto name : {playback::BeforeOption, playback::AfterOption, playback::BeginOption, playback::EndOption})
			EXPECT_EQ(playback::DefaultDurationMs, options.Get(name)->GetInt()) << name;

		EXPECT_TRUE(options.Get("Tool/Visual/Perspective/Fit Text")->GetBool());
		EXPECT_EQ(0, options.Get("Tool/Visual/Perspective/Tag Policy")->GetInt());
		// 4 by default: two digits with a 0.1 px rounding budget refuses drags
		// that only need one more decimal, and CompactField already shortens
		// every field to the fewest digits that fit, so a higher cap costs
		// nothing on lines that never needed it.
		EXPECT_EQ(4, options.Get("Tool/Visual/Perspective/Decimal Places")->GetInt());
		EXPECT_DOUBLE_EQ(0.1, options.Get("Tool/Visual/Perspective/Shape Tolerance")->GetDouble());
		EXPECT_DOUBLE_EQ(1.0, options.Get("Tool/Visual/Nudge/Rotate Step")->GetDouble());
		EXPECT_DOUBLE_EQ(15.0, options.Get("Tool/Visual/Nudge/Rotate Step Large")->GetDouble());
		EXPECT_DOUBLE_EQ(1.0, options.Get("Tool/Visual/Nudge/Scale Step")->GetDouble());
		EXPECT_DOUBLE_EQ(10.0, options.Get("Tool/Visual/Nudge/Scale Step Large")->GetDouble());
		EXPECT_DOUBLE_EQ(1.0, options.Get("Tool/Visual/Nudge/Origin Step")->GetDouble());
		EXPECT_DOUBLE_EQ(10.0, options.Get("Tool/Visual/Nudge/Origin Step Large")->GetDouble());
	}
}

TEST_F(lagi_option, syntax_background_round_trip) {
	auto const json = util::read_default_config();
	constexpr auto file = "data/options/tmp";
	constexpr char legacy[] = R"({"Colour":{"Subtitle":{"Background":"#fff"}},"String":""})";
	std::ofstream(file) << R"({"Colour":{"Subtitle":{"Background":"#123456"}}})";
	for (auto literal : {"rgb(10, 20, 30)", "#abc", "#AABBCC", "&H332211&", "&H80332211", "&H80332211&", ""}) {
		agi::Options options(file, {json.data(), json.size()}, agi::Options::FLUSH_SKIP);
		options.ConfigUser();
		EXPECT_EQ(agi::Color(18, 52, 86), options.Get("Colour/Subtitle/Background")->GetColor());
		std::vector<std::string> keys;
		for (std::string prefix : {"Colour/Subtitle/Syntax/Background/", "Colour/Dark/Subtitle/Syntax/Background/"}) {
			EXPECT_NO_THROW(options.Get(prefix + "Error")->GetColor());
			for (auto name : {"Brackets", "Comment", "Drawing Command", "Drawing X", "Drawing Y", "Karaoke Template",
			                  "Karaoke Variable", "Line Break", "Normal", "Parameters", "Slashes", "Tags"}) {
				keys.push_back(prefix + name);
				options.Get(keys.back())->SetString(literal);
			}
		}
		options.Flush();
		agi::Options reopened(file, {json.data(), json.size()}, agi::Options::FLUSH_SKIP);
		reopened.ConfigUser();
		for (auto const& key : keys)
			EXPECT_EQ(literal, reopened.Get(key)->GetString()) << key;
	}
	agi::Options old(file, legacy, agi::Options::FLUSH_SKIP);
	old.ConfigUser();
	EXPECT_EQ(agi::Color(18, 52, 86), old.Get("Colour/Subtitle/Background")->GetColor());
}

TEST_F(lagi_option, syntax_background_rejects_invalid_values_and_unrelated_type_changes) {
	constexpr auto file = "data/options/tmp";
	constexpr char defaults[] = R"({"Colour/Subtitle/Syntax/Background/Normal":"","String":"ok","Color":"#fff"})";
	for (auto bad : {"rgb(256,0,0)", "#12345678", "#ggg", "123", "oops"}) {
		std::ofstream(file) << R"({"String":"#abc","Color":"text","Colour/Subtitle/Syntax/Background/Normal":")" << bad << R"("})";
		agi::Options options(file, defaults, agi::Options::FLUSH_SKIP);
		options.ConfigUser();
		EXPECT_EQ("", options.Get("Colour/Subtitle/Syntax/Background/Normal")->GetString());
		EXPECT_EQ("ok", options.Get("String")->GetString());
		EXPECT_EQ(agi::Color(255, 255, 255), options.Get("Color")->GetColor());
	}
}

TEST_F(lagi_option, spectrum_threads_upgrade_and_round_trip) {
	constexpr auto key = "Audio/Renderer/Spectrum/Threads";
	for (auto file : util::default_configs) {
		SCOPED_TRACE(file);
		auto const json = util::read_default_config(file);
		agi::fs::Copy(conf_ok, "data/options/tmp");
		{
			agi::Options options("data/options/tmp", {json.data(), json.size()});
			options.ConfigUser();
			EXPECT_EQ(1, options.Get(key)->GetInt());
			options.Get(key)->SetInt(0);
		}
		agi::Options reopened("data/options/tmp", {json.data(), json.size()}, agi::Options::FLUSH_SKIP);
		reopened.ConfigUser();
		EXPECT_EQ(0, reopened.Get(key)->GetInt());
		reopened.Get(key)->Reset();
		EXPECT_EQ(1, reopened.Get(key)->GetInt());
	}
}

TEST_F(lagi_option, retired_options_survive_upgrade_and_rollback) {
	constexpr auto file = "data/options/tmp";
	static const char old_defaults[] = R"({"Valid":"","Path":{"Dictionary":""},
		"App":{"Auto":{"Check For Updates":true}},"Version":{"Next Check":0},
		"Tool":{"Spell Checker":{"Language":"en_US","Skip Comments":false},"Thesaurus":{"Language":""}}})";
	std::ofstream(file) << R"({"Path":{"Dictionary":"custom"},
		"App":{"Auto":{"Check For Updates":false}},"Version":{"Next Check":2000000000},
		"Tool":{"Spell Checker":{"Language":"fr","Skip Comments":true},"Thesaurus":{"Language":"de"}}})";
	for (int launch = 0; launch < 2; ++launch) {
		agi::Options options(file, default_opt);
		options.ConfigUser();
		EXPECT_THROW(options.Get("Path/Dictionary"), agi::InternalError);
		EXPECT_THROW(options.Get("App/Auto/Check For Updates"), agi::InternalError);
		EXPECT_THROW(options.Get("Version/Next Check"), agi::InternalError);
		options.Get("Valid")->SetString("edited");
	}
	agi::Options rollback(file, old_defaults, agi::Options::FLUSH_SKIP);
	rollback.ConfigUser();
	EXPECT_EQ("edited", rollback.Get("Valid")->GetString());
	EXPECT_EQ("custom", rollback.Get("Path/Dictionary")->GetString());
	EXPECT_FALSE(rollback.Get("App/Auto/Check For Updates")->GetBool());
	EXPECT_EQ(2000000000, rollback.Get("Version/Next Check")->GetInt());
	EXPECT_EQ("fr", rollback.Get("Tool/Spell Checker/Language")->GetString());
	EXPECT_TRUE(rollback.Get("Tool/Spell Checker/Skip Comments")->GetBool());
	EXPECT_EQ("de", rollback.Get("Tool/Thesaurus/Language")->GetString());
}

TEST_F(lagi_option, construct_from_file) {
	EXPECT_NO_THROW(agi::Options(conf_ok, default_opt, agi::Options::FLUSH_SKIP));
}

TEST_F(lagi_option, nonexistent_file) {
	EXPECT_NO_THROW(agi::Options("", default_opt, agi::Options::FLUSH_SKIP));
}

TEST_F(lagi_option, get_existing_option) {
	agi::Options opt(conf_ok, default_opt, agi::Options::FLUSH_SKIP);
	ASSERT_NO_THROW(opt.Get("Valid"));
	ASSERT_NO_THROW(opt.Get("Valid")->GetString());
	EXPECT_STREQ("This is valid", opt.Get("Valid")->GetString().c_str());
}

TEST_F(lagi_option, get_nonexistant_option) {
	agi::Options opt(conf_ok, default_opt, agi::Options::FLUSH_SKIP);
	EXPECT_THROW(opt.Get("Nonexistant option"), agi::InternalError);
}

TEST_F(lagi_option, flush_skip) {
	agi::fs::Copy("data/options/string.json", "data/options/tmp");
	{
		agi::Options opt("data/options/tmp", default_opt, agi::Options::FLUSH_SKIP);
		ASSERT_NO_THROW(opt.Get("Valid")->SetString(""));
	}
	EXPECT_TRUE(util::compare("data/options/string.json", "data/options/tmp"));
}

TEST_F(lagi_option, flush_no_skip) {
	agi::fs::Copy("data/options/string.json", "data/options/tmp");
	{
		agi::Options opt("data/options/tmp", default_opt);
		ASSERT_NO_THROW(opt.Get("Valid")->SetString(""));
	}
	EXPECT_FALSE(util::compare("data/options/string.json", "data/options/tmp"));
}

TEST_F(lagi_option, existent_but_invalid_file_uses_default) {
	agi::Options opt("data/options/null.json", default_opt, agi::Options::FLUSH_SKIP);
	EXPECT_NO_THROW(opt.Get("Valid")->GetString());
	EXPECT_THROW(opt.Get("Null"), agi::Exception);
}

TEST_F(lagi_option, arrays) {
	agi::Options opt("", all_types, agi::Options::FLUSH_SKIP);

	EXPECT_NO_THROW(opt.Get("Array/String")->GetListString());
	EXPECT_NO_THROW(opt.Get("Array/Integer")->GetListInt());
	EXPECT_NO_THROW(opt.Get("Array/Double")->GetListDouble());
	EXPECT_NO_THROW(opt.Get("Array/Boolean")->GetListBool());
	EXPECT_NO_THROW(opt.Get("Array/Color")->GetListColor());
}

TEST_F(lagi_option, bad_default_throws_and_null_is_rejected) {
	EXPECT_THROW(agi::Options("", "{\"Null\" : null}", agi::Options::FLUSH_SKIP), agi::Exception);
}

TEST_F(lagi_option, nested_options) {
	const char conf[] = R"raw({ "a" : { "b" : { "c" : { "c" : "value" } } } })raw";
	ASSERT_NO_THROW(agi::Options("", conf, agi::Options::FLUSH_SKIP));
	agi::Options opt("", conf, agi::Options::FLUSH_SKIP);
	ASSERT_NO_THROW(opt.Get("a/b/c/c"));
	ASSERT_NO_THROW(opt.Get("a/b/c/c")->GetString());
	EXPECT_STREQ("value", opt.Get("a/b/c/c")->GetString().c_str());
}

TEST_F(lagi_option, heterogeneous_arrays_rejected) {
	EXPECT_NO_THROW(agi::Options("", "{ \"key\" : [ { \"bool\" : true }] }", agi::Options::FLUSH_SKIP));
	EXPECT_THROW(agi::Options("", "{ \"key\" : [ { \"bool\" : true }, { \"double\" : 1.0 } ] }", agi::Options::FLUSH_SKIP), agi::Exception);
}

TEST_F(lagi_option, set_works) {
	agi::Options opt("", all_types, agi::Options::FLUSH_SKIP);

	ASSERT_NO_THROW(opt.Get("Integer")->SetInt(1000));
	EXPECT_EQ(1000, opt.Get("Integer")->GetInt());

	ASSERT_NO_THROW(opt.Get("String")->SetString("Hello"));
	EXPECT_EQ("Hello", opt.Get("String")->GetString());
}

TEST_F(lagi_option, flush_roundtrip) {
	agi::fs::Remove("data/options/tmp");

	{
		agi::Options opt("data/options/tmp", all_types);
		EXPECT_NO_THROW(opt.Get("Integer")->SetInt(1));
		EXPECT_NO_THROW(opt.Get("Double")->SetDouble(1.1));
		EXPECT_NO_THROW(opt.Get("String")->SetString("hello"));
		EXPECT_NO_THROW(opt.Get("Color")->SetColor(agi::Color("rgb(255,255,255)")));
		EXPECT_NO_THROW(opt.Get("Boolean")->SetBool(true));

		EXPECT_NO_THROW(opt.Get("Array/Integer")->SetListInt({1}));
		EXPECT_NO_THROW(opt.Get("Array/Double")->SetListDouble({1.1}));
		EXPECT_NO_THROW(opt.Get("Array/String")->SetListString({"hello"}));
		EXPECT_NO_THROW(opt.Get("Array/Color")->SetListColor({agi::Color("rgb(255,255,255)")}));
		EXPECT_NO_THROW(opt.Get("Array/Boolean")->SetListBool({true}));
	}

	{
		agi::Options opt("data/options/tmp", all_types);
		ASSERT_NO_THROW(opt.ConfigUser());

		EXPECT_EQ(1, opt.Get("Integer")->GetInt());
		EXPECT_EQ(1.1, opt.Get("Double")->GetDouble());
		EXPECT_STREQ("hello", opt.Get("String")->GetString().c_str());
		EXPECT_STREQ("rgb(255, 255, 255)", opt.Get("Color")->GetColor().GetRgbFormatted().c_str());
		EXPECT_EQ(true, opt.Get("Boolean")->GetBool());

		EXPECT_EQ(1, opt.Get("Array/Integer")->GetListInt().size());
		EXPECT_EQ(1, opt.Get("Array/Double")->GetListDouble().size());
		EXPECT_EQ(1, opt.Get("Array/String")->GetListString().size());
		EXPECT_EQ(1, opt.Get("Array/Color")->GetListColor().size());
		EXPECT_EQ(1, opt.Get("Array/Boolean")->GetListBool().size());

		EXPECT_EQ(1, opt.Get("Array/Integer")->GetListInt().front());
		EXPECT_EQ(1.1, opt.Get("Array/Double")->GetListDouble().front());
		EXPECT_STREQ("hello", opt.Get("Array/String")->GetListString().front().c_str());
		EXPECT_STREQ("rgb(255, 255, 255)", opt.Get("Array/Color")->GetListColor().front().GetRgbFormatted().c_str());
		EXPECT_EQ(true, opt.Get("Array/Boolean")->GetListBool().front());
	}
}

TEST_F(lagi_option, retired_spectrum_palette_falls_back_without_changing_waveform) {
	const char path[] = "data/options/old-spectrum.json";
	const char defaults[] = R"({"Colour":{"Audio Display":{"Spectrum":"Icy Blue","Waveform":"Green"}}})";
	{
		std::ofstream out(path);
		ASSERT_TRUE(out);
		out << R"({"Colour":{"Audio Display":{"Spectrum":"Ember","Waveform":"Icy Blue"}}})";
	}
	agi::Options options(path, defaults, agi::Options::FLUSH_SKIP);
	options.ConfigUser();
	EXPECT_EQ("Icy Blue", options.Get("Colour/Audio Display/Spectrum")->GetString());
	EXPECT_EQ("Icy Blue", options.Get("Colour/Audio Display/Waveform")->GetString());
	agi::fs::Remove(path);
}

TEST_F(lagi_option, scalar_colors_preserve_alpha_and_opaque_rgb_on_disk) {
	const char path[] = "data/options/color-round-trip.json";
	const char defaults[] = R"({"Color":"#000"})";
	struct ColorCase {
		const char *input;
		agi::Color expected;
		const char *saved;
	};
	const ColorCase cases[] = {
		{.input = "&H80D03010", .expected = {16, 48, 208, 128}, .saved = "&H80D03010"},
		{.input = "&HFFD03010", .expected = {16, 48, 208, 255}, .saved = "&HFFD03010"},
		{.input = "&H00D03010", .expected = {16, 48, 208}, .saved = "rgb(16, 48, 208)"},
		{.input = "rgb(16,48,208)", .expected = {16, 48, 208}, .saved = "rgb(16, 48, 208)"},
	};
	for (auto const& [input, expected, saved] : cases) {
		SCOPED_TRACE(input);
		{
			std::ofstream out(path);
			ASSERT_TRUE(out);
			out << R"({"Color":")" << input << R"("})";
		}
		agi::Options opt(path, defaults, agi::Options::FLUSH_SKIP);
		opt.ConfigUser();
		EXPECT_EQ(expected, opt.Get("Color")->GetColor());
		opt.Flush();

		std::ifstream in(path);
		auto const config = agi::json_util::parse(in);
		json::Object const& colors = config;
		EXPECT_EQ(saved, static_cast<json::String const&>(colors.at("Color")));

		agi::Options reloaded(path, defaults, agi::Options::FLUSH_SKIP);
		reloaded.ConfigUser();
		EXPECT_EQ(expected, reloaded.Get("Color")->GetColor());
	}
	agi::fs::Remove(path);
}

TEST_F(lagi_option, mixed_valid_and_invalid_in_user_conf_loads_all_valid) {
	const char def[] = "{\"1\" : false, \"2\" : 1, \"3\" : false }";
	agi::Options opt("data/options/all_bool.json", def, agi::Options::FLUSH_SKIP);
	ASSERT_NO_THROW(opt.ConfigUser());
	EXPECT_EQ(true, opt.Get("1")->GetBool());
	EXPECT_EQ(1, opt.Get("2")->GetInt());
	EXPECT_EQ(true, opt.Get("3")->GetBool());
}

TEST_F(lagi_option, empty_object_works) {
	EXPECT_NO_THROW(agi::Options("", "{ \"obj\" : {} }", agi::Options::FLUSH_SKIP));
}

TEST_F(lagi_option, unknown_array_type) {
	EXPECT_THROW(agi::Options("", "{ \"arr\" : [ { \"float\" : 5.0 } ] }"), agi::Exception);
}

TEST_F(lagi_option, malformed_arrays) {
	EXPECT_THROW(agi::Options("", "{ \"arr\" : [ {} ] }"), agi::Exception);
	EXPECT_THROW(agi::Options("", "{ \"arr\" : [ { \"double\" : 5.0 }, {} ] }"), agi::Exception);
	EXPECT_THROW(agi::Options("", "{ \"arr\" : [ { \"double\" : 5.0, \"int\" : 5 } ] }"), agi::Exception);
}

TEST_F(lagi_option, int_vs_double) {
	agi::Options opt("", "{ \"int\" : 5, \"double\" : 5.0 }", agi::Options::FLUSH_SKIP);
	EXPECT_NO_THROW(opt.Get("int")->GetInt());
	EXPECT_NO_THROW(opt.Get("double")->GetDouble());
}

TEST_F(lagi_option, user_int_coerces_onto_default_double) {
	const char def[] = R"({"step" : 1.0})";
	{
		std::ofstream out("data/options/tmp");
		ASSERT_TRUE(out);
		out << R"({"step" : 3})";
	}
	agi::Options opt("data/options/tmp", def, agi::Options::FLUSH_SKIP);
	ASSERT_NO_THROW(opt.ConfigUser());
	EXPECT_DOUBLE_EQ(3.0, opt.Get("step")->GetDouble());
}

TEST_F(lagi_option, empty_lists_survive_a_disk_round_trip) {
	const auto path = "data/options/empty-lists-round-trip.json";
	{
		agi::Options opt(path, all_types, agi::Options::FLUSH_SKIP);
		opt.Get("Array/String")->SetListString({});
		opt.Get("Array/Integer")->SetListInt({});
		opt.Get("Array/Double")->SetListDouble({});
		opt.Get("Array/Boolean")->SetListBool({});
		opt.Get("Array/Color")->SetListColor({});
		opt.Flush();
	}

	agi::Options opt(path, all_types, agi::Options::FLUSH_SKIP);
	opt.ConfigUser();
	EXPECT_TRUE(opt.Get("Array/String")->GetListString().empty());
	EXPECT_TRUE(opt.Get("Array/Integer")->GetListInt().empty());
	EXPECT_TRUE(opt.Get("Array/Double")->GetListDouble().empty());
	EXPECT_TRUE(opt.Get("Array/Boolean")->GetListBool().empty());
	EXPECT_TRUE(opt.Get("Array/Color")->GetListColor().empty());
	agi::fs::Remove(path);
}

TEST_F(lagi_option, empty_arrays_require_a_user_list_with_a_known_type) {
	const char path[] = "data/options/empty-arrays.json";
	const char empty[] = R"({"Valid":[],"Unknown":[]})";
	EXPECT_THROW(agi::Options("", empty, agi::Options::FLUSH_SKIP), agi::Exception);
	{
		std::ofstream out(path);
		ASSERT_TRUE(out);
		out << empty;
	}

	agi::Options opt(path, default_opt, agi::Options::FLUSH_SKIP);
	std::istringstream next(empty);
	EXPECT_THROW(opt.ConfigNext(next), agi::Exception);
	opt.ConfigUser();
	EXPECT_EQ("This is valid", opt.Get("Valid")->GetString());
	EXPECT_THROW(opt.Get("Unknown"), agi::InternalError);
	agi::fs::Remove(path);
}

TEST_F(lagi_option, native_grid_inherits_legacy_opt_in_only_when_unset) {
	const char path[] = "data/options/grid.json";
	const char key[] = "Subtitle/Grid/Native/Enabled";
	const char defaults[] = R"({"Subtitle":{"Grid":{"Native":{"Enabled":false}}}})";
	auto load = [&](char const *json) {
		std::ofstream(path) << json;
		agi::Options opt(path, defaults, agi::Options::FLUSH_SKIP);
		opt.ConfigUser();
		return opt.Get(key)->GetBool();
	};
	EXPECT_TRUE(load(R"({"Subtitle":{"Grid":{"Skia":{"Enabled":true,"ClearType":true}}}})"));
	EXPECT_FALSE(load(R"({"Subtitle":{"Grid":{"Skia":{"Enabled":true},"Native":{"Enabled":false}}}})"));
	EXPECT_TRUE(load(R"({"Subtitle":{"Grid":{"Skia":{"Enabled":false},"Native":{"Enabled":true}}}})"));
	agi::fs::Remove(path);
}

TEST_F(lagi_option, commands_load_an_empty_list_and_migrate_a_legacy_string) {
	const char path[] = "data/options/empty-commands.json";
	const char key[] = "Subtitle/Edit Box/Command Buttons/Commands";
	const char defaults[] = R"({"Subtitle":{"Edit Box":{"Command Buttons":{"Commands":[{"string":"edit/font"}]}}}})";
	{
		std::ofstream out(path);
		ASSERT_TRUE(out);
		out << R"({"Subtitle":{"Edit Box":{"Command Buttons":{"Commands":"edit/font,edit/line/copy"}}}})";
	}
	{
		agi::Options opt(path, defaults, agi::Options::FLUSH_SKIP);
		opt.ConfigUser();
		EXPECT_EQ((std::vector<std::string>{"edit/font", "edit/line/copy"}), opt.Get(key)->GetListString());
		opt.Get(key)->SetListString({});
		opt.Flush();
	}

	agi::Options opt(path, defaults, agi::Options::FLUSH_SKIP);
	opt.ConfigUser();
	EXPECT_TRUE(opt.Get(key)->GetListString().empty());
	agi::fs::Remove(path);
}

#define CHECK_TYPE(str, type) \
	do { \
		agi::Options opt("", "{ \"" str "\" : \"" str "\" }", agi::Options::FLUSH_SKIP); \
		EXPECT_NO_THROW(opt.Get(str)->Get##type()); \
	} while (false)

TEST_F(lagi_option, color_vs_string) {
	CHECK_TYPE("#", String);
	CHECK_TYPE("#a", String);
	CHECK_TYPE("#abc", Color);
	CHECK_TYPE("#aabbcc", Color);
	CHECK_TYPE("#aabb", String);

	CHECK_TYPE("&", String);
	CHECK_TYPE("&H000000&", Color);
	CHECK_TYPE("&H00000000", Color);
}
