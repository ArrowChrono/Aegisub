#pragma once

#include "ass_language_cases.h"
#include "../../src/automation/lua_ass.h"
#include <lua.hpp>
#include <algorithm>
#include <memory>
#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>

namespace ass_cases {
template <class Render>
void CheckSweep(Render render) {
	std::unique_ptr<lua_State, decltype(&lua_close)> state(luaL_newstate(), lua_close);
	auto L = state.get();
	ASSERT_NE(nullptr, L);
	luaL_openlibs(L);
	Automation4::PreloadAss(L);
	auto event = [](std::string const& tags) {
		return R"({\an5\pos(320,180)\fs144\bord10\shad0)" + tags + "}HHHH";
	};
	auto script = [&](std::string const& tags) {
		auto s = Script(event(tags));
		s.insert(s.find("WrapStyle"), "LayoutResX: 640\nLayoutResY: 360\n");
		return s;
	};
	std::string highlight = R"(\1c&H0000FF&\3c&HFF0000&)";
	auto base = render(script(""), 700);
	auto lit = render(script(highlight), 700);
	ASSERT_EQ(640u * 360 * 4, base.size());
	ASSERT_EQ(base.size(), lit.size());
	EXPECT_NE(base, lit);
	EXPECT_NE(lit, render(script(R"(\1c&H0000FF&)"), 700));
	EXPECT_NE(lit, render(script(R"(\kf100)"), 700));
	EXPECT_NE(lit, render(script(highlight + R"(\clip(180,150,460,210))"), 700));
	// Compare authored edits to an independent spelling within each renderer.
	ASSERT_EQ(0, luaL_dostring(L, R"lua(
	    local ass = require 'aegisub.ass'
	    local d = ass.parse([[{\an5\pos(280,180)\fs144\bord10\shad0\t(0,500,\1c&H00FF00&\1a&H00&\fscx100)}HHHH]])
	    local edit, scope = d:edit(), {transform='only'}
	    edit:set_argument(d:find('pos'),1,320)
	    edit:set_argument(d:find('t'),2,1000)
	    edit:replace(d:find('1c',scope),ass.tag.color(1,255,0,0))
	    edit:set_value(d:find('1a',scope),96)
	    edit:set_argument(d:find('fscx',scope),1,80)
	    return edit:apply()
	)lua")) << lua_tostring(L, -1);
	auto edited = Script(lua_tostring(L, -1));
	lua_pop(L, 1);
	auto reference = Script(event(R"(\t(0,1000,\1c&H0000FF&\1a&H60&\fscx80))"));
	auto negative = Script(event(R"(\1c&H00FF00&\fscx75)"));
	for (int ms : {0, 500, 1999}) {
		SCOPED_TRACE(ms);
		auto expected = render(reference, ms);
		EXPECT_TRUE(expected == render(edited, ms));
		EXPECT_TRUE(expected != render(negative, ms));
	}
	for (bool vertical : {false, true}) {
		lua_pushboolean(L, vertical);
		lua_setglobal(L, "vertical");
		ASSERT_EQ(0, luaL_dostring(L, R"lua(
            local ass = require 'aegisub.ass'
            local t = ass.tag
            local function pair(extra, fill, outline)
                local doc = ass.parse([[{\an5\pos(320,180)\fs144\bord10\shad0]] .. extra .. [[}HHHH]])
                local function layer(clip, colors)
                    local edit = doc:edit()
                    local start = clip(100, 100, vertical and 540 or 100, vertical and 100 or 260)
                    edit:append(doc:block(1), {start, t.transform(200, 1200, {clip(100,100,540,260)})})
                    if colors then edit:append(doc:block(1), colors) end
                    return edit:apply()
                end
                return layer(t.iclip) .. '\nDialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,' .. layer(t.clip, {fill,outline})
            end
            return pair('', t.color(1,255,0,0), t.color(3,0,0,255)),
                   pair([[\alpha&H60&\blur1]], t.color(1,255,255,255), t.color(3,0,255,0))
        )lua"))
			<< lua_tostring(L, -1);
		auto generated = [&](int index) {
			auto s = Script(lua_tostring(L, index));
			s.insert(s.find("WrapStyle"), "LayoutResX: 640\nLayoutResY: 360\n");
			return s;
		};
		auto animated = generated(-2), same = generated(-1);
		lua_pop(L, 2);
		std::string translucent = R"(\alpha&H60&\blur1)";
		auto single = render(script(translucent), 700);
		EXPECT_NE(single, render(script(translucent) + "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,," + event(translucent) + "\n", 700));
		for (int ms : {100, 200, 450, 700, 950, 1200, 1300}) {
			SCOPED_TRACE(testing::Message() << vertical << " at " << ms);
			auto actual = render(animated, ms);
			ASSERT_EQ(base.size(), actual.size());
			auto expected = base;
			int edge = 100 + std::clamp(ms - 200, 0, 1000) * (vertical ? 160 : 440) / 1000;
			int counts[2][2]{};
			for (int y = 0; y < 360; ++y)
				for (int x = 0; x < 640; ++x) {
					int i = (640 * y + x) * 4;
					bool swept = (vertical ? y : x) < edge;
					if (swept) std::copy_n(lit.data() + i, 4, expected.data() + i);
					if (base[i + 1] == 255 && base[i] == base[i + 2] && (base[i] == 0 || base[i] == 255)) ++counts[swept][base[i] == 255];
				}
			if (ms == 700)
				for (auto& side : counts)
					for (int n : side) EXPECT_GT(n, 100);
			if (auto dir = std::getenv("AEGISUB_SWEEP_STUDY")) {
				auto path = std::filesystem::path(dir) / ((vertical ? "y" : "x") + std::to_string(ms));
				std::ofstream(path.string() + ".bgra", std::ios::binary).write(reinterpret_cast<char const *>(actual.data()), actual.size());
				std::ofstream diff(path.string() + ".pgm", std::ios::binary);
				diff << "P5\n640 360\n255\n";
				for (size_t i = 0; i < actual.size(); i += 4) diff.put(std::equal(actual.data() + i, actual.data() + i + 4, expected.data() + i) ? 0 : 255);
				ASSERT_TRUE(diff.good());
			}
			EXPECT_TRUE(expected == actual);
			EXPECT_TRUE(single == render(same, ms));
		}
	}
}
}
