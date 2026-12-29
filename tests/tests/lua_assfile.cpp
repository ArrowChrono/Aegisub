#include <main.h>
#include "ass_language_cases.h"
#include "../../src/ass/workspace.h"

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/auto4_lua.h"
#include "../../src/automation/automation_host.h"
#include "../../src/automation/automation_lua_runtime.h"
#include "../../src/automation/automation_mutation_journal.h"
#include "../../src/automation/lua_ass.h"
#include "../../src/subtitle_grid_folding.h"
#include "../../src/subtitle_history.h"
#include "../../src/transient_font_set.h"

#include <libaegisub/lua/script_reader.h>
#include <lua.hpp>

#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace Automation4;

class JournalHost final : public AutomationHost {
	std::shared_ptr<AutomationMutationJournal> journal = std::make_shared<AutomationMutationJournal>();

	public:
	[[nodiscard]] std::shared_ptr<AutomationMutationJournal> GetMutationJournal() const override { return journal; }
	[[nodiscard]] bool HasProjectContext() const override { return false; }
	[[nodiscard]] void const *ProjectContextIdentity() const override { return nullptr; }
	[[nodiscard]] AutomationProjectSnapshot CaptureProjectSnapshot() const override { return {}; }
	[[nodiscard]] AutomationMediaState const& Media() const override { throw std::logic_error("Unexpected media access"); }
	[[nodiscard]] AutomationUiProxy& Ui() override { throw std::logic_error("Unexpected UI access"); }
	[[nodiscard]] AutomationUiProxy const& Ui() const override { throw std::logic_error("Unexpected UI access"); }
	[[nodiscard]] std::optional<agi::fs::path> TryGetFileName() const override { return std::nullopt; }
	[[nodiscard]] agi::fs::path DecodePath(std::string const&) const override { throw std::logic_error("Unexpected path lookup"); }
	[[nodiscard]] std::optional<AutomationProjectPropertiesView> TryGetProjectProperties() const override { return std::nullopt; }

	void ExpectDelete(std::vector<int> const& indices, std::vector<std::string> const& before) const {
		auto const records = journal->GetRecords();
		ASSERT_EQ(1U, records.size());
		auto const& deletion = records.front();
		EXPECT_EQ(AutomationMutationRecordKind::Delete, deletion.kind);
		EXPECT_EQ(indices, deletion.indices);
		ASSERT_EQ(before.size(), deletion.before_lines.size());
		for (size_t i = 0; i < before.size(); ++i) {
			EXPECT_EQ(before[i], deletion.before_lines[i].raw);
		}
	}
};

class lua_assfile : public ::testing::Test {
	protected:
	AssFile file;
	std::unique_ptr<lua_State, decltype(&lua_close)> state{luaL_newstate(), lua_close};
	std::shared_ptr<Automation4::LuaAssFile> subtitles;

	void SetUp() override {
		ASSERT_NE(nullptr, state);
		luaL_openlibs(state.get());
		lua_newtable(state.get());
		lua_setglobal(state.get(), "aegisub");
		for (int row = 0; row < 4; ++row) {
			auto *line = new AssDialogue;
			line->Text = "line " + std::to_string(row);
			file.Events.push_back(*line);
		}
		file.Commit("initial lines", AssFile::COMMIT_DIAG_ADDREM);
	}

	void BeginScript() {
		subtitles = Automation4::LuaAssFile::Create(state.get(), &file, true, true);
		lua_setglobal(state.get(), "subs");
	}

	void CheckDelete(char const *script, std::vector<int> const& indices, std::vector<std::string> const& expected) {
		std::vector<std::string> before;
		before.reserve(indices.size());
		for (int index : indices) {
			before.push_back(std::next(file.Events.begin(), index - 1)->GetEntryData());
		}

		auto host = std::make_shared<JournalHost>();
		LuaSetAutomationHost(state.get(), host);
		BeginScript();
		ASSERT_EQ(0, luaL_dostring(state.get(), script)) << lua_tostring(state.get(), -1);
		host->ExpectDelete(indices, before);
		subtitles->ProcessingComplete("delete");

		std::vector<std::string> remaining;
		for (auto const& line : file.Events) {
			remaining.push_back(line.Text.get());
		}
		EXPECT_EQ(expected, remaining);
	}
};
}

TEST_F(lua_assfile, read_only_language_query_matches_workspace_and_stc_reset_sources) {
	using namespace aegisub::ass;
	auto base = new AssStyle;
	base->outline_w = 2;
	file.Styles.push_back(*base);
	auto alt = new AssStyle;
	alt->name = "Alt";
	alt->outline_w = 5;
	file.Styles.push_back(*alt);
	auto& line = file.Events.front();
	line.Text = ass_cases::R02;
	line.End = 2000;
	for (auto target : LanguageTargets{}.Models()) {
		auto doc = Workspace{}.Update(file, 1, 1, target);
		auto snapshot = doc->Find(line.Id);
		auto result = snapshot->At(500).Sample(12, field::BorderX);
		ASSERT_TRUE(result);
		EXPECT_EQ(target == Target::Libass ? 5 : 2, result->value.number);
		EXPECT_EQ((TextSpan{12, 1}), result->text);
		EXPECT_EQ(target == Target::Libass ? 2U : 1U, result->inputs.size());
	}
	subtitles = Automation4::LuaAssFile::Create(state.get(), &file);
	lua_setglobal(state.get(), "subs");
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local a = subs.ass_query(3, 'libass', 500, 12, 'xbord')
 local b = subs.ass_query(3, 'VSFilter', 500, 12, 'xbord')
 assert(a.value == 5 and b.value == 2 and a.start == 12 and b.length == 1)
 assert(#a.inputs == 2 and a.inputs[1].start == 6 and a.inputs[2].start == 1)
 assert(#b.inputs == 1 and b.inputs[1].start == 6)
 for _, model in ipairs({'libass', 'VSFilter'}) do
   local sample = subs.ass_query_batch(model, {{3, 500, 12, 'xbord'}})[1]
   local single = model == 'libass' and a or b
   assert(sample.value == single.value and sample.start == single.start and #sample.inputs == #single.inputs)
 end
 local function denied()
   return pcall(subs.ass_preview, 3, 12, 1, 'blur', '1', 'libass')
 end
 local ok, message = denied()
 assert(not ok and message:find('read-only', 1, true), message)
 local resumed, success, err = coroutine.resume(coroutine.create(denied))
 assert(resumed and not success and err == message, tostring(err))
 assert(not pcall(subs.ass_query, 3.5, 'libass', 500, 12, 'xbord'))
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
}

TEST_F(lua_assfile, language_impact_uses_staged_sources_and_retains_unknown_coverage) {
	file.Styles.push_back(*new AssStyle);
	auto& event = file.Events.front();
	event.Text = "original";
	event.Start = 1000;
	event.End = 3000;
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local row = subs[2]
 row.text = [[{\blur2}甲{\blur4}B]]
 subs[2] = row
 impact = subs.ass_impact
 local ok, result = coroutine.resume(coroutine.create(function(...) return impact(...) end), 2, 'libass', 1500, 1)
 assert(ok, result)
 assert(result.name == 'blur' and result.span.start == 1 and result.span.length == 6)
 assert(not result.time_dependent and not result.no_effect and #result.ranges == 1)
 local r = result.ranges[1]
 assert(r.start == 8 and r.length == 3 and r.field == 'blur' and r.coverage == 'static')
 assert(r.state == 'known' and r.reason == subs.ass_query(2, 'libass', 1500, 8, 'blur').reason)
 assert(impact(2, 'libass', 1500, 8) == nil)
 assert(not pcall(impact, 1, 'libass', 1500, 1))
 assert(not pcall(impact, 2, 'libass', 1500, -1))
 assert(not pcall(impact, 2, 'libass', 1500, #row.text + 1))
 row.text = [[{\t(0,1000,\blur6)}A]]
 subs[2] = row
 local inner = impact(2, 'libass', 1500, row.text:find('blur', 1, true)-1)
 assert(inner.name == 'blur' and inner.time_dependent and inner.ranges[1].coverage == 'point')
 row.text = [[{\t(0,1000,\clip(0,0,80,80))}ABC]]
 subs[2] = row
 for _, target in ipairs({'libass', 'VSFilter', 'VSFilterMod'}) do
   local clip = impact(2, target, 1500, 11)
   assert(clip.name == 'clip' and clip.span.start == 11 and clip.span.length == 16, clip.name)
 end
 row.text = [[{\lua(f)}A{\1img(tile.png,1,1)}B]]
 subs[2] = row
 local script = impact(2, 'VSFilterMod', 1500, 1)
 assert(script.state == 'unsupported' and not script.no_effect and script.time_dependent)
 assert(#script.ranges >= 64)
 local fields, count = {}, 0
 for _, range in ipairs(script.ranges) do
   assert(range.coverage == 'unresolved')
   if not fields[range.field] then fields[range.field], count = true, count + 1 end
 end
 assert(count == 64 and fields['4img'] and fields.xbord)
 saved_impact = result
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("original", event.Text.get());
	EXPECT_EQ(0, luaL_dostring(state.get(), "assert(saved_impact.ranges[1].start == 8 and not pcall(impact, 2, 'libass', 1500, 1))")) << lua_tostring(state.get(), -1);
}

TEST_F(lua_assfile, language_references_follow_staged_style_ordinals_and_aliases) {
	file.Styles.push_back(*new AssStyle);
	for (int width : {3, 7}) {
		auto* style = new AssStyle;
		style->name = "Foo";
		style->outline_w = width;
		style->UpdateData();
		file.Styles.push_back(*style);
	}
	auto& event = file.Events.front();
	event.Text = R"({\rFoo2}A{\rFoo2}B)";
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local refs = subs.ass_references
 assert(#refs(2, 'libass') == 0)
 local old = refs(2, 'VSFilter')
 assert(#old == 1 and old[1] == 4)
 assert(subs.ass_query(4, 'VSFilter', 0, 8, 'xbord').value == 3)
 local row = subs[5]
 row.style = 'Foo2'
 subs[5] = row
 local both = refs(2, 'VSFilter')
 assert(#both == 2 and both[1] == 4 and both[2] == 5)
 assert(#old == 1 and #refs(2, 'libass') == 0)
 local style = subs[3]
 style.outline = 3
 subs[3] = style
 assert(#refs(2, 'VSFilter') == 0)
 assert(not pcall(refs, 4, 'libass'))
 assert(not pcall(refs, 0, 'libass'))
 assert(not pcall(refs, 2, 'bogus'))
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ(7, file.Styles.back().outline_w);
}

TEST_F(lua_assfile, language_batch_samples_staged_rows_and_retains_results_after_cancel) {
	file.LoadDefault(false);
	file.SetScriptInfo("PlayResX", "640");
	file.SetScriptInfo("PlayResY", "360");
	auto& first = file.Events.front();
	first.Text = "original";
	first.Start = 1000;
	first.End = 3000;
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local style, index
 for i = 1, #subs do
   if subs[i].class == 'style' then style = i end
   if not index and subs[i].class == 'dialogue' then index = i end
 end
 local s = subs[style]
 s.outline = 7
 subs[style] = s
 local row = subs[index]
 row.text = [[{\blur2\t(0,1000,\blur6)}甲]]
 local byte = #row.text - #'甲'
 subs[index] = row
 row.text = [[{\blur9}B]]
 subs.append(row)
 local last = #subs
 batch = subs.ass_query_batch
 local requests = {{index, 1500, byte, 'blur'}, {last, 1500, 8, 'blur'},
                   {index, 1000, byte, 'blur'}, {index, 2000, byte, 'blur'},
                   {index, 1500, byte, 'xbord'}, {index, 1500, byte, 'blur'}}
 local ok, results = coroutine.resume(coroutine.create(function()
   return batch('libass', requests, 1280, 720)
 end))
 assert(ok, results)
 saved_batch = results
 assert(#results == 6 and results[1].value == 4 and results[2].value == 9)
 assert(results[3].value == 2 and results[4].value == 6 and results[5].value == 7)
 assert(results[1].start == byte and results[1].length == 3)
 results[1].inputs[1].start = -1
 assert(results[6].inputs[1].start > 0 and results[6].value == 4)
 assert(#batch('VSFilter', {}) == 0)
 assert(not pcall(batch, 'bogus', requests))
 assert(not pcall(batch, 'libass', {}, 0, 720))
 assert(not pcall(batch, 'libass', {{style, 1000, 0, 'blur'}}))
 assert(not pcall(batch, 'libass', {{index, 1000, 0, 'blur'}, {last, 1500, 100, 'blur'}}))
 assert(not pcall(batch, 'libass', {[2] = requests[1]}))
 assert(not pcall(batch, 'libass', {{index, 1000, 0, 'blur', 0}}))
 assert(subs[index].text == [[{\blur2\t(0,1000,\blur6)}甲]])
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("original", first.Text.get());
	EXPECT_EQ(4U, file.Events.size());
	ASSERT_EQ(0, luaL_dostring(state.get(), "assert(saved_batch[6].value == 4 and not pcall(batch, 'libass', {}))")) << lua_tostring(state.get(), -1);
}

TEST_F(lua_assfile, language_query_does_not_stage_script_info) {
	file.SetScriptInfo("WrapStyle", "2");
	auto host = std::make_shared<JournalHost>();
	LuaSetAutomationHost(state.get(), host);
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), "assert(subs.ass_query(2, 'libass', 0, 0, 'q').value == 2)")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	auto records = host->GetMutationJournal()->GetRecords();
	ASSERT_EQ(1U, records.size());
	EXPECT_EQ(AutomationMutationRecordKind::Cancel, records.front().kind);
	EXPECT_EQ((std::vector<int>{0, 0}), records.front().indices);
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local header = subs[1]
 header.value = '1'
 subs[1] = header
 assert(subs.ass_query(2, 'libass', 0, 0, 'q').value == 1)
 assert(subs.ass_query_batch('libass', {{2, 0, 0, 'q'}})[1].value == 1)
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ(2, file.GetScriptInfoAsInt("WrapStyle"));
}

TEST_F(lua_assfile, language_query_tracks_staged_mod_script_dispatch) {
	file.SetScriptInfo("Lua", "unresolved.lua");
	file.Events.front().Text = R"({\fs20}ABC)";
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local function size(target) return subs.ass_query(2, target, 0, 7, 'fs') end
 local opaque = size('VSFilterMod')
 assert(opaque.state == 'unsupported' and opaque.reason == 'unsupported_renderer_script')
 assert(opaque.value == nil and opaque.inputs[1].start == 1 and opaque.inputs[1].length == 5)
 assert(size('libass').value == 20 and size('VSFilter').value == 20)
 local header = subs[1]
 header.value = ''
 subs[1] = header
 assert(size('VSFilterMod').value == 20)
 header.value = 'other.lua'
 subs[1] = header
 assert(size('VSFilterMod').state == 'unsupported')
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("unresolved.lua", file.GetScriptInfo("Lua"));
}

TEST_F(lua_assfile, legacy_karaoke_overflow_can_be_caught_without_mutating_the_snapshot) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
	local row = subs[1]
	row.text = [[{\K4294967297}A]]
	assert(not pcall(aegisub.parse_karaoke_data, row))
	assert(subs[1].text == 'line 0')
	row.text = [[{\K20}B]]
	assert(aegisub.parse_karaoke_data(row)[1].duration == 200)
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
}

TEST_F(lua_assfile, staged_karaoke_reports_target_clock_and_syllable_boundaries) {
	file.Styles.push_back(*new AssStyle);
	auto& row = file.Events.front();
	row.Start = 1000;
	row.End = 3000;
	row.Text = "original";
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
	local row = subs[2]
	row.text = [[{\k20}A{\kt80\K40}BBBB]]
	subs[2] = row
	for _, target in ipairs({'libass', 'VSFilter', 'VSFilterMod'}) do
		local point = subs.ass_query(2, target, 2000, #row.text - 1, 'kf')
		assert(point.value == 0.5 and point.state == 'known')
		assert(point.start_cs == 80 and point.end_cs == 120)
	end
	row.text = [[{\kt50.59\kf20.99}A]]
	subs[2] = row
	local byte = #row.text - 1
	local standard = subs.ass_query(2, 'libass', 1500, byte, 'k')
	local mod = subs.ass_query(2, 'VSFilterMod', 1500, byte, 'k')
	assert(standard.start_cs == 50.5 and standard.end_cs == 71.4)
	assert(mod.start_cs == 50 and mod.end_cs == 70)
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("original", file.Events.front().Text.get());
}

TEST_F(lua_assfile, language_queries_sample_staged_rows_and_return_owned_sources) {
	file.Styles.push_back(*new AssStyle);
	auto& row = file.Events.front();
	row.Start = 1000;
	row.End = 3000;
	row.Text = R"({\fad(1000,0)}A)";
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local function query(target)
   return subs.ass_query(2, target, 1500, 14, 'fad')
 end
 saved_query = subs.ass_query
 saved = query('libass')
 assert(saved.value == 127 and saved.start == 14 and saved.length == 1)
 assert(saved.inputs[1].start == 1 and saved.inputs[1].length == 12)
 local mod = query('VSFilterMod')
 assert(query('VSFilter').value == 127 and mod.value == 127 and mod.state == saved.state)
 assert(mod.inputs[1].start == 1 and mod.inputs[1].length == 12)
 assert(not pcall(query, 'bogus'))
 assert(not pcall(subs.ass_query, 1, 'libass', 1500, 0, 'blur'))
 local style = subs[1]
 style.outline = 7
 subs[1] = style
 local line = subs[2]
 line.text = [[{\blur2}B]]
 subs[2] = line
 local new = subs.ass_query(2, 'libass', 1500, 8, 'blur')
 assert(subs.ass_query(2, 'libass', 1500, 8, 'xbord').value == 7)
 assert(new.value == 2 and new.inputs[1].start == 1)
 assert(not pcall(query, 'libass'))
 line.text = [[{\fs60\t(0,1000,\fshp10\fsvp-20\z20)}B]]
 subs[2] = line
 local byte = #line.text - 1
 local shifted = subs.ass_query(2, 'VSFilterMod', 1500, byte, 'fshp')
 assert(shifted.value == 5 and shifted.unit == 'px' and #shifted.inputs == 2)
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'z').value == 10)
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'fsvp').value == -10)
 assert(subs.ass_query(2, 'libass', 1500, byte, 'fs').value == 15)
 assert(subs.ass_query(2, 'VSFilter', 1500, byte, 'z').state == 'unsupported')
 line.text = [[{\blur4\xblur8\t(0,1000,\blur2)}B]]
 subs[2] = line
 byte = #line.text - 1
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'xblur').value == 5)
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'yblur').value == 3)
 assert(subs.ass_query(2, 'VSFilter', 1500, byte, 'blur').value == 3)
 line.text = [[{\pos(160,120,10)\pos(320,100)}B]]
 subs[2] = line
 byte = #line.text - 1
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'z').value == 10)
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'pos').state == 'unsupported')
 line.text = [[{\rndsA\rnd4\rndx1.24}B]]
 subs[2] = line
 byte = #line.text - 1
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'rnds').value == 10)
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'rndx').value == 1.125)
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'rndy').value == 4)
 line.text = [[{\b1\blendadd}B]]
 subs[2] = line
 byte = #line.text - 1
 assert(subs.ass_query(2, 'VSFilterMod', 1500, byte, 'blend').value == 2)
 assert(subs.ass_query(2, 'libass', 1500, byte, 'b').value == 0)
 line.text = [[{\t(0,1000,\distort(2,0,2,1,0,1))}B]]
 subs[2] = line
 byte = #line.text - 1
 local warp = subs.ass_query(2, 'VSFilterMod', 1500, byte, 'distort')
 assert(warp.value == 1 and #warp.corners == 6 and #warp.inputs == 2)
 assert(warp.corners[1] == 1.5 and warp.corners[3] == 1.5 and warp.corners[6] == 1)
 line.text = [[{\jitter(10,20,30,40,500,12)}B]]
 subs[2] = line
 byte = #line.text - 1
 local jitter = subs.ass_query(2, 'VSFilterMod', 1500, byte, 'jitter')
 assert(jitter.value == 1 and jitter.dx == 7 and jitter.dy == -20.875)
 assert(jitter.period_ms == 500 and jitter.seed == 12)
 line.text = [[{\1vc(&H0000FF&,&H00FF00&,&HFF0000&,&HFFFFFF&)\1va(&H00&,&H40&,&H80&,&HFF&)}B]]
 subs[2] = line
 byte = #line.text - 1
 local colors = subs.ass_query(2, 'VSFilterMod', 1500, byte, '1vc')
 local alphas = subs.ass_query(2, 'VSFilterMod', 1500, byte, '1va')
 assert(colors.corners[1] == 255 and colors.corners[3] == 16711680 and colors.corners[4] == 16777215)
 assert(alphas.corners[2] == 64 and alphas.corners[4] == 255)
 line.text = [[{\q2}A\nB\hC]]
 subs[2] = line
 local wrap = subs.ass_query(2, 'VSFilter', 1500, 5, 'q')
 assert(wrap.decoded_text == 'A\nB' .. string.char(194, 160) .. 'C' and wrap.start == 5 and wrap.length == 7)
 line.text = [[{\clip(100.8,90.8,160.8,120.8)}A]]
 subs[2] = line
 byte = #line.text - 1
 local rect = subs.ass_query(2, 'VSFilter', 1500, byte, 'clip')
 assert(rect.rectangle[1] == 100.8 and rect.rectangle_grid[1] == 101 and rect.rectangle_grid[4] == 121)
 assert(subs.ass_query(2, 'libass', 1500, byte, 'clip').rectangle_grid[1] == 100)
 line.text = [[<strong>A</strong>]]
 subs[2] = line
 local strong = subs.ass_query(2, 'VSFilter', 1500, 8, 'b')
 assert(strong.value == 1 and strong.inputs[1].start == 0 and strong.inputs[1].length == 8)
 assert(#subs.ass_query(2, 'libass', 1500, 8, 'b').inputs == 0)
 line.text = [[{\fs60\lua(ass_core_absent_91265,1)}B]]
 subs[2] = line
 byte = #line.text - 1
 local opaque = subs.ass_query(2, 'VSFilterMod', 1500, byte, 'fs')
 assert(opaque.state == 'unsupported' and opaque.reason == 'unsupported_renderer_script' and opaque.value == nil)
 assert(subs.ass_query(2, 'VSFilter', 1500, byte, 'fs').value == 60)
 line.text = [[{\1img(tile.png,1,2)}B]]
 subs[2] = line
 byte = #line.text - 1
 local image = subs.ass_query(2, 'VSFilterMod', 1500, byte, '1img')
 assert(image.state == 'missing_context' and image.reason == 'missing_image_context' and #image.inputs == 1)
 line.text = [[{\bord8px}B]]
 subs[2] = line
 local bad = subs.ass_query(2, 'libass', 1500, 7, 'blur')
 assert(#bad.diagnostics > 0 and bad.diagnostics[1].span.start == 7 and bad.diagnostics[1].span.length == 2)
 collectgarbage('collect')
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ(R"({\fad(1000,0)}A)", row.Text.get());
	ASSERT_EQ(0, luaL_dostring(state.get(), "collectgarbage('collect') assert(saved.value == 127 and saved.inputs[1].length == 12 and not pcall(saved_query, 2, 'libass', 1500, 14, 'fad'))")) << lua_tostring(state.get(), -1);
}

TEST_F(lua_assfile, measurement_validates_batches_and_tracks_staged_indices) {
	file.Styles.push_back(*new AssStyle);
	auto& row = file.Events.front();
	row.Start = 1000;
	row.End = 2000;
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 measure = subs.ass_measure
 batch = subs.ass_measure_batch
 local o = {provider='libass', scene='isolated', canvas='playres'}
 assert(#batch({}, o) == 0)
 assert(not pcall(measure, 2, 1000, {provider='other'}))
 assert(not pcall(measure, 2, 1000, {bounds={'ink','unknown'}}))
 assert(not pcall(measure, 2, 1000, {detail='units'}))
 assert(not pcall(batch, {}, {detail=true}))
 assert(measure(2,1000,o).layout == nil)
 o.detail = 'runs'
 assert(not pcall(batch, {{2,1000},{1,1000}}, o))
 assert(not pcall(batch, {[2]={2,1000}}, o))
 assert(not pcall(batch, {{2,1000.5}}, o))
 assert(measure(2,1000,o).state == 'missing_context')
 local line = subs[2]
 line.comment = true
 subs.insert(2,line)
 saved = batch({{3,2000},{2,1000},{3,999},{3,1000}},o)
 assert(saved[1].state == 'inactive' and saved[2].reason == 'comment')
 assert(saved[3].state == 'inactive' and saved[4].state == 'missing_context')
 assert(saved[2].layout.reason == 'comment' and saved[2].layout.runs == nil)
 assert(saved[4].layout.state == 'missing_context')
 subs.delete(2)
 line.comment = false
 line.style = 'Absent'
 subs[2] = line
 assert(measure(2,1000,o).reason == 'missing_style')
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ(4U, file.Events.size());
	EXPECT_EQ("Default", row.Style.get());
	EXPECT_EQ(0, luaL_dostring(state.get(), "assert(saved[1].video_ms == 2000 and not pcall(measure,2,1000,{}) and not pcall(batch,{},{}))"));
}

TEST_F(lua_assfile, measurement_read_only_reports_canvas_and_font_limits) {
	file.SetScriptInfo("LayoutResX", "640");
	file.SetScriptInfo("LayoutResY", "360");
	file.Styles.push_back(*new AssStyle);
	auto fonts = std::make_shared<TransientFontSet>();
	fonts->fonts.emplace_back();
	file.SetTransientFonts(fonts);
	subtitles = Automation4::LuaAssFile::Create(state.get(), &file);
	lua_setglobal(state.get(), "subs");
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local partial = subs.ass_measure(4, 0, {output_width=640})
 assert(partial.state == 'missing_context' and partial.reason == 'incomplete_canvas')
 local r = subs.ass_measure(4, 0, {canvas='playres', bounds={'coverage'}, detail='runs'})
 assert(r.layout.state == 'unsupported' and r.layout.reason == 'font_environment')
 assert(r.play_width == 640 and r.layout_height == 360 and r.output_width == 640 and r.storage_height == 360)
 assert(r.state == 'unsupported' and r.reason == 'font_environment' and r.coverage.left == nil)
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
}

TEST_F(lua_assfile, measurement_alias_and_isolated_coverage_follow_staged_styles) {
	file.SetScriptInfo("PlayResX", "320");
	file.SetScriptInfo("PlayResY", "180");
	file.Styles.push_back(*new AssStyle);
	for (auto& row : file.Events) {
		row.End = 2000;
		row.Text = R"({\an5\pos(160,90)\frz10\fscx120}AB\NCD)";
	}
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local o = {provider='vsfilter', bounds={'logical','ink','coverage'}, output_width=640, output_height=270,
            storage_width=320, storage_height=180}
 local a = subs.ass_measure(4,500,o)
 o.provider = 'kasane'
 local r = subs.ass_measure_batch({{5,500},{4,500},{4,500}},o)
 local b = r[2]
 assert(a.requested_provider == 'vsfilter' and a.provider == 'kasane' and b.requested_provider == 'kasane')
 assert(a.state == b.state and a.reason == b.reason and b.provider == a.provider)
 assert(a.layout == nil and b.layout == nil)
 assert(a.state == 'ok' or a.state == 'unavailable' or a.state == 'unsupported')
 for _,name in ipairs(o.bounds) do
   assert(a[name].state == b[name].state and a[name].reason == b[name].reason)
   for _,edge in ipairs({'left','right','top','bottom'}) do assert(a[name][edge] == b[name][edge]) end
 end
 if a.state == 'ok' then
   assert(a.logical.pre_transform and a.lines == 2 and a.ink.right > a.ink.left)
   assert(#a.line_bounds == 2 and a.line_bounds[1].logical.pre_transform)
   if a.coverage.state == 'ok' then
     assert(a.coverage.right > a.coverage.left)
     local isolated=subs.ass_measure(4,500,{scene='isolated',canvas='playres'})
     assert(isolated.coverage.state=='ok',isolated.reason)
     if os.getenv('AEGISUB_EFFECTS_BENCH') then
       for _,kind in ipairs{'logical','coverage'} do
         for _,step in ipairs{0,100} do
           local requests={{4,500},{5,500+step},{6,500+2*step},{7,500+3*step}}
           local options={canvas='playres',bounds={kind}}
           for _,batch in ipairs{false,true} do
             local times={}
             for trial=1,10 do
               local start=os.clock()
               local results={}
               if batch then results=subs.ass_measure_batch(requests,options)
               else for j,p in ipairs(requests) do results[j]=subs.ass_measure(p[1],p[2],options) end end
               times[trial]=(os.clock()-start)*1000
               for _,item in ipairs(results) do assert(item[kind].left) end
             end
             local cold=table.remove(times,1)
             table.sort(times)
             print(kind,step,batch,cold,times[5],times[9])
           end
         end
       end
     end
   end
 end
 b.ink.left = -999
 assert(r[3].ink.left ~= -999)
 o.provider = 'libass'
 assert(subs.ass_measure(4,500,o).state == 'unsupported')
 o.scene = 'isolated'
 o.bounds = {'coverage'}
 local row = subs[5]
 row.text = [[{\alpha&HFF&}Transparent]]
 subs[5] = row
 o.detail = 'runs'
 local pair = subs.ass_measure_batch({{4,500},{5,500}},o)
 if pair[1].state == 'unavailable' then return end
 assert(pair[1].layout.state == 'unsupported' and pair[1].layout.reason == 'isolated_coverage_only')
 assert(pair[1].layout.runs == nil and pair[2].layout.state == 'unsupported')
 assert(pair[2].state == 'empty' and pair[2].coverage.left == nil)
 local c = pair[1].coverage
 assert(c.state == 'ok' and c.left < 160 and c.right > 160 and c.top < 90 and c.bottom > 90)
 local style = subs[3]
 style.fontsize = style.fontsize * 2
 subs[3] = style
 local d = subs.ass_measure(4,500,o).coverage
 assert(d.right - d.left > c.right - c.left)
 o.coordinates = 'output'
 local p = subs.ass_measure(4,500,o).coverage
 assert(p.left == d.left*2 and math.abs(p.bottom - d.bottom*1.5) < 1e-6)
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ(file.Events.front().Text.get(), std::next(file.Events.begin())->Text.get());
}

TEST_F(lua_assfile, measurement_backdrops_follow_staged_ink) {
	file.SetScriptInfo("PlayResX", "320");
	file.SetScriptInfo("PlayResY", "180");
	auto style = new AssStyle;
	style->font = "Arial";
	style->fontsize = 64;
	style->UpdateData();
	file.Styles.push_back(*style);
	auto& row = file.Events.front();
	row.Text = R"({\an5\pos(160,90)\bord8\shad5\blur2}O)";
	row.End = 2000;
	BeginScript();
	ASSERT_TRUE(agi::lua::LoadFile(state.get(), AEGISUB_PROJECT_SOURCE_DIR "/tests/fixtures/ass-language/backdrop.lua")) << lua_tostring(state.get(), -1);
	ASSERT_EQ(0, lua_pcall(state.get(), 0, 1, 0)) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ(R"({\an5\pos(160,90)\bord8\shad5\blur2}O)", row.Text.get());
	if (lua_isstring(state.get(), -1)) GTEST_SKIP() << lua_tostring(state.get(), -1);
}

TEST_F(lua_assfile, layout_consumers_use_staged_source_and_keep_owned_results) {
	file.SetScriptInfo("PlayResX", "320");
	file.SetScriptInfo("PlayResY", "180");
	auto style = new AssStyle;
	style->font = "Arial";
	style->fontsize = 32;
	style->UpdateData();
	file.Styles.push_back(*style);
	auto& row = file.Events.front();
	row.Text = R"({\an7\pos(15,25)}漢字|かんじ)";
	row.End = 2000;
	Automation4::PreloadAss(state.get());
	BeginScript();
	ASSERT_TRUE(agi::lua::LoadFile(state.get(), AEGISUB_PROJECT_SOURCE_DIR "/tests/fixtures/ass-language/layout.lua")) << lua_tostring(state.get(), -1);
	ASSERT_EQ(0, lua_pcall(state.get(), 0, 1, 0)) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ(4U, file.Events.size());
	EXPECT_EQ(R"({\an7\pos(15,25)}漢字|かんじ)", row.Text.get());
	if (lua_isstring(state.get(), -1)) GTEST_SKIP() << lua_tostring(state.get(), -1);
	lua_setglobal(state.get(), "saved_layout");
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 collectgarbage('collect')
 local run = saved_layout.runs[1]
 assert(run.logical.left == 15 and run.source_spans[1].start == #[[{\an7\pos(15,25)}]])
 )lua")) << lua_tostring(state.get(), -1);
}

TEST_F(lua_assfile, language_query_uses_explicit_storage_and_staged_play_resolution) {
	file.SetScriptInfo("PlayResX", "320");
	file.SetScriptInfo("PlayResY", "360");
	file.Styles.push_back(*new AssStyle);
	auto& row = file.Events.front();
	row.Start = 1000;
	row.End = 3000;
	row.Text = R"({\mover(80,80,80,80,0,0,40,40,0,1000)\org(160,100,240,100,100,200)}A)";
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local function query(name, time, ...)
   return subs.ass_query(4, 'VSFilterMod', time, #subs[4].text-1, name, ...)
 end
 assert(query('pos', 1500, 640, 360).x == 110)
 assert(query('pos', 1500).x == 120)
 assert(query('org', 2200, 640, 360).x == 160)
 assert(query('org', 2200).reason == 'missing_resolution')
 local header = subs[1]
 assert(header.key == 'PlayResX')
 header.value = '640'
 subs[1] = header
 assert(query('pos', 1500, 640, 360).x == 120)
 assert(query('org', 2200, 640, 360).x == 200)
 assert(not pcall(query, 'pos', 1500, 640))
 assert(not pcall(query, 'pos', 1500, 0, 360))
 assert(not pcall(query, 'pos', 1500, 640, -1))
 assert(not pcall(query, 'pos', 1500, 640.5, 360))
 header.value = '0'
 subs[1] = header
 local ok, reason = pcall(query, 'pos', 1500, 640, 360)
 assert(not ok and reason:find('missing_resolution', 1, true))
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("320", file.GetScriptInfo("PlayResX"));
}

TEST_F(lua_assfile, geometry_queries_keep_independent_slots_and_source_bytes) {
	file.Styles.push_back(*new AssStyle);
	auto& row = file.Events.front();
	row.Start = 1000;
	row.End = 3000;
	row.Text = "ABC";
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local line = subs[2]
 line.text = [[{\moves3(80,80,240,240,400,80)\pos(320,100)\org(160,100,240,100)}A]]
 subs[2] = line
 local function query(target, name) return subs.ass_query(2, target, 2000, #line.text-1, name) end
 local mod = query('VSFilterMod', 'pos')
 assert(mod.x == 240 and mod.y == 160 and mod.inputs[1].start == 1)
 local standard = query('libass', 'pos')
 assert(standard.x == 240 and standard.y == 240)
 local org = query('VSFilterMod', 'org')
 assert(org.x == 200 and org.y == 100)
 line.text = [[{\pos(160,120,10)\org(160,100,240,100,100,200)}A]]
 subs[2] = line
 local projected = query('VSFilterMod', 'pos')
 assert(projected.state == 'unsupported' and projected.reason == 'mod_position_projection')
 assert(projected.x == nil and projected.y == nil and projected.inputs[1].start == 1)
 assert(projected.authored_xyz[1] == 160 and projected.authored_xyz[2] == 120 and projected.authored_xyz[3] == 10)
 assert(query('VSFilter', 'pos').authored_xyz == nil and query('libass', 'pos').authored_xyz == nil)
 local missing = query('VSFilterMod', 'org')
 assert(missing.state == 'missing_context' and missing.reason == 'missing_resolution' and missing.x == nil)
 line.text = [[甲{\clip(0,0,200,160)\iclip(2,m 160 160 l 240 160 240 320 160 320)\movevc(20,0)}A]]
 subs[2] = line
 saved_mask = query('VSFilterMod', 'clip')
 assert(saved_mask.rectangle[3] == 200 and not saved_mask.rectangle_inverse)
 assert(saved_mask.vector_inverse and saved_mask.vector_scale == 2)
 assert(saved_mask.dx == 20 and saved_mask.dy == 0)
 local path = saved_mask.vector_span
 assert(line.text:sub(path.start+1, path.start+path.length) == saved_mask.vector_path)
 assert(query('libass', 'clip').dx == nil)
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("ABC", row.Text.get());
	ASSERT_EQ(0, luaL_dostring(state.get(), "collectgarbage('collect') assert(saved_mask.vector_path == 'm 160 160 l 240 160 240 320 160 320')")) << lua_tostring(state.get(), -1);
}

TEST_F(lua_assfile, language_check_preserves_target_failure_details_without_staging) {
	file.Styles.push_back(*new AssStyle);
	auto& row = file.Events.front();
	row.Text = "A<i>B</i>";
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local check = subs.ass_check
 local original = subs[2].text
 local single = check(2, 0, 1, 'blur', '3', 'libass')
 assert(single.allowed and single.models[1] == 'libass' and single.models[2] == nil)
 local markup = check(2, 0, 1, 'blur', '3', 'libass', 'VSFilter')
 assert(not markup.allowed and markup.reason == 'unmodeled_markup')
 assert(markup.target == 'VSFilter' and markup.field == nil and markup.candidate == nil)
 local border = check(2, 0, 1, 'bord', '3', 'libass')
 assert(not border.allowed and border.reason == 'unsupported_context')
 assert(border.target == 'libass' and border.field == 'bord')
 assert(border.original_value == nil and border.candidate_value == nil)
 local invalid = check(2, 0, 1, 'fs', '20', 'libass')
 assert(not invalid.allowed and invalid.reason == 'outside_grant' and invalid.target == nil)
 assert(subs[2].text == original)
 local line = subs[2]
 line.text = 'Banner'
 for _, effect in ipairs({'template syl', 'Banner;10'}) do
   line.effect = effect
   subs[2] = line
   local protected = check(2, 0, 1, 'blur', '3', 'VSFilter')
   assert(not protected.allowed and protected.reason == 'unsupported_context' and protected.target == 'VSFilter')
   assert(protected.candidate == nil and subs[2].text == 'Banner' and subs[2].effect == effect)
 end
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("A<i>B</i>", row.Text.get());
}

TEST_F(lua_assfile, language_check_is_a_read_only_decision_about_one_candidate) {
	file.Styles.push_back(*new AssStyle);
	auto& row = file.Events.front();
	row.Text = "甲B乙";
	subtitles = Automation4::LuaAssFile::Create(state.get(), &file);
	lua_setglobal(state.get(), "subs");
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local denied = subs.ass_check(2, 3, 1, 'blur', '3', 'libass', 'VSFilter')
 assert(not denied.allowed and denied.reason == 'read_only' and denied.candidate == nil)
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"lua(
 local check = subs.ass_check
 local original = subs[2].text
 local ok, result = coroutine.resume(coroutine.create(function()
   return check(2, 3, 1, 'blur', '3', 'libass', 'VSFilter')
 end))
 assert(ok, result)
 assert(result.allowed and result.changed and result.evidence == 'model')
 assert(result.models[1] == 'libass' and result.models[2] == 'VSFilter')
 assert(result.source == original and result.candidate == [[甲{\blur3}B{\blur0}乙]])
 assert(result.candidate == subs.ass_preview(2, 3, 1, 'blur', '3', 'libass', 'VSFilter'))
 assert(result.change.start == 3 and result.change.length == 1 and result.change.replacement == [[{\blur3}B{\blur0}]])
 assert(subs[2].text == original)
 local same = check(2, 3, 1, 'blur', '0', 'libass')
 assert(same.allowed and not same.changed and same.candidate == original and same.change == nil)
 local mod = check(2, 3, 1, 'blur', '3', 'libass', 'VSFilterMod')
 assert(not mod.allowed and mod.reason == 'unsupported_target' and mod.candidate == nil and mod.evidence == nil)
 assert(check(2, 3, 1, 'fs', '44', 'libass').reason == 'outside_grant')
 assert(check(2, 1, 1, 'blur', '3', 'libass').reason == 'split_token')
 assert(check(2, 3, 1, 'blur', '3', 'libass', 'libass').reason == 'duplicate_target')
 local line = subs[2]
 line.text = [[{\t(\blur6)}ABC]]
 subs[2] = line
 local changed = check(2, #line.text - 2, 1, 'blur', '3', 'libass')
 local accepted, reason = pcall(subs.ass_preview, 2, #line.text - 2, 1, 'blur', '3', 'libass')
 assert(not accepted and reason:find('invalid_argument', 1, true), reason)
 assert(not changed.allowed and changed.reason == 'invalid_argument', changed.reason)
 saved_decision, saved_check = result, check
 )lua")) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("甲B乙", row.Text.get());
	EXPECT_EQ(0, luaL_dostring(state.get(), "assert(saved_decision.source == '甲B乙' and not pcall(saved_check, 2, 3, 1, 'blur', '3', 'libass'))")) << lua_tostring(state.get(), -1);
}

TEST_F(lua_assfile, language_preview_is_bounded_and_published_only_by_the_host) {
	file.Styles.push_back(*new AssStyle);
	file.Events.front().Text = "ABC";
	SubtitleHistory history;
	agi::signal::Connection connection = file.AddUndoManager([&](AssFileCommit commit) {
		history.Record(file, commit, [] { return SubtitleHistoryBookmark{}; }, 20);
	});
	file.Commit("", AssFile::COMMIT_NEW);
	auto script = R"lua(
 local line = subs[2]
 local plan = subs.ass_preview
 assert(not pcall(plan, 2, 1, 1, '2c', '&H000000&', 'libass'))
 assert(not pcall(plan, 2, 1, 1, 'xbord', '3', 'libass'))
 assert(not pcall(plan, 2, 1, 1, 'blur', '3', 'libass', 'VSFilterMod'))
 assert(not pcall(plan, 2, 1, 1, 'blur', '3'))
 assert(not pcall(plan, 2, 1, 4, 'blur', '3', 'libass'))
 line.text = plan(2, 1, 1, 'blur', '3', 'libass', 'VSFilter')
 assert(line.text == [[A{\blur3}B{\blur0}C]] and subs[2].text == 'ABC')
 subs[2] = line
 assert(subs.ass_query(2, 'libass', 0, 9, 'blur').value == 3)
 )lua";
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), script)) << lua_tostring(state.get(), -1);
	subtitles->Cancel();
	EXPECT_EQ("ABC", file.Events.front().Text.get());
	EXPECT_FALSE(history.CanUndo());
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), script)) << lua_tostring(state.get(), -1);
	subtitles->ProcessingComplete("preview");
	EXPECT_EQ(R"(A{\blur3}B{\blur0}C)", file.Events.front().Text.get());
	ASSERT_TRUE(history.Undo(file, [](SubtitleHistoryBookmark const&) {}));
	EXPECT_EQ("ABC", file.Events.front().Text.get());
	EXPECT_FALSE(history.CanUndo());
}

TEST_F(lua_assfile, scalar_cycles_publish_once_or_cancel) {
	Automation4::PreloadAss(state.get());
	std::vector<std::string> original{R"({\blur1\t(\blur6)}A|)", R"({\bord4}B)", R"({\alpha&H00&}C{switch})", "D"};
	size_t i = 0;
	for (auto& line : file.Events) line.Text = original.at(i++);
	SubtitleHistory history;
	agi::signal::Connection connection = file.AddUndoManager([&](AssFileCommit commit) {
		history.Record(file, commit, [] { return SubtitleHistoryBookmark{}; }, 20);
	});
	file.Commit("", AssFile::COMMIT_NEW);
	auto read = [&] {
		std::vector<std::string> result;
		for (auto const& line : file.Events) result.push_back(line.Text.get());
		return result;
	};
	char const *cycles = R"lua(
 local ass=require'aegisub.ass'
 local selected={}
 for i=1,#subs do
   if subs[i].class=='dialogue' then selected[#selected+1]=i end
 end
 assert(#selected==4)
 local function cycle(index,name,sequence)
   local row=selected[index]
   local line=subs[row]
   local doc=ass.parse(line.text)
   local tag=doc:find(name,{block='initial'})
   local edit=doc:edit()
   if tag then
     local next=1
     local step=line.text:sub(-8)=='{switch}' and -1 or 1
     for index,value in ipairs(sequence) do
       if tag.value==value then next=(index-1+step)%#sequence+1; break end
     end
     edit:set_value(tag,sequence[next])
   else edit:prepend_tag(name,sequence[1]) end
   line.text=edit:apply()
   subs[row]=line
 end
 cycle(1,'blur',{0.6,1,1.2})
 cycle(2,'bord',{1,2,4})
 cycle(3,'alpha',{0,128,255})
 cycle(4,'blur',{0.6,1,1.2})
 )lua";
	for (bool fail : {false, true}) {
		BeginScript();
		ASSERT_EQ(0, luaL_dostring(state.get(), cycles)) << lua_tostring(state.get(), -1);
		if (fail) {
			ASSERT_NE(0, luaL_dostring(state.get(), "require('aegisub.ass').parse(''):edit():prepend_tag('blur',-1)"));
			EXPECT_STREQ("invalid_value", lua_tostring(state.get(), -1));
			lua_pop(state.get(), 1);
		}
		subtitles->Cancel();
		EXPECT_EQ(original, read());
		EXPECT_FALSE(history.CanUndo());
	}
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), cycles)) << lua_tostring(state.get(), -1);
	subtitles->ProcessingComplete("Cycles");
	EXPECT_EQ((std::vector<std::string>{R"({\blur1.2\t(\blur6)}A|)", R"({\bord1}B)", R"({\alpha&HFF&}C{switch})", R"({\blur0.6}D)"}), read());
	ASSERT_TRUE(history.Undo(file, [](SubtitleHistoryBookmark const&) {}));
	EXPECT_EQ(original, read());
	EXPECT_FALSE(history.CanUndo());
}

TEST_F(lua_assfile, replacing_fold_boundaries_preserves_identity_and_group) {
	auto& folding = file.Folding();
	ASSERT_TRUE(folding.Create(file, 0, 2));
	file.Commit("fold lines", AssFile::COMMIT_FOLD);
	auto const group_id = folding.Groups().front().id;
	std::vector<int> original_ids;
	for (auto const& line : file.Events)
		original_ids.push_back(line.Id);

	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		for _, index in ipairs({1, 3}) do
			local line = subs[index]
			line.text = "edited boundary " .. index
			subs[index] = line
		end
	)")) << lua_tostring(state.get(), -1);
	subtitles->ProcessingComplete("edit boundaries");

	std::vector<AssDialogue const *> lines;
	for (auto const& line : file.Events)
		lines.push_back(&line);
	ASSERT_EQ(4u, lines.size());
	for (size_t row = 0; row < lines.size(); ++row)
		EXPECT_EQ(original_ids[row], lines[row]->Id);
	EXPECT_EQ("edited boundary 1", lines[0]->Text.get());
	EXPECT_EQ("edited boundary 3", lines[2]->Text.get());
	ASSERT_EQ(1u, folding.Groups().size());
	EXPECT_EQ(group_id, folding.Groups().front().id);
	EXPECT_EQ(0, folding.Groups().front().start);
	EXPECT_EQ(2, folding.Groups().front().end);
	EXPECT_TRUE(folding.IsCollapsed(folding.Groups().front()));
	EXPECT_EQ(-1, folding.SourceToDisplay(2));
	EXPECT_EQ(1, folding.SourceToDisplay(3));
}

TEST_F(lua_assfile, appending_copy_keeps_distinct_identity_after_indexed_update) {
	auto const original_id = file.Events.front().Id;
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		line.text = "edited original"
		subs[1] = line
		subs.append(line)
	)")) << lua_tostring(state.get(), -1);
	subtitles->ProcessingComplete("edit and copy");

	EXPECT_EQ(original_id, file.Events.front().Id);
	EXPECT_NE(original_id, file.Events.back().Id);
	EXPECT_EQ("edited original", file.Events.front().Text.get());
	EXPECT_EQ("edited original", file.Events.back().Text.get());
}

TEST_F(lua_assfile, delete_removes_single_line) {
	CheckDelete("subs.delete(2)", {2}, {"line 0", "line 2", "line 3"});
}

TEST_F(lua_assfile, nil_assignment_deletes_indexed_line) {
	CheckDelete("subs[2] = nil", {2}, {"line 0", "line 2", "line 3"});
}

TEST_F(lua_assfile, nil_assignment_rejects_out_of_range_index) {
	auto host = std::make_shared<JournalHost>();
	LuaSetAutomationHost(state.get(), host);
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local ok, err = pcall(function() subs[5] = nil end)
		assert(not ok and err:find("Out of range line index", 1, true), err)
		assert(#subs == 4)
	)")) << lua_tostring(state.get(), -1);
	EXPECT_FALSE(subtitles->DebugHasPendingModifications());
	EXPECT_EQ(0U, host->GetMutationJournal()->RecordCount());
}

TEST_F(lua_assfile, delete_ignores_duplicate_arguments) {
	CheckDelete("subs.delete(1, 1, 3)", {1, 3}, {"line 1", "line 3"});
}

TEST_F(lua_assfile, delete_ignores_duplicate_table_indices) {
	CheckDelete("subs.delete({3, 1, 3, 1})", {1, 3}, {"line 1", "line 3"});
}

TEST_F(lua_assfile, delete_rejects_invalid_middle_argument_before_removing_lines) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		assert(not pcall(subs.delete, 1, 5, 3))
		assert(#subs == 4)
	)")) << lua_tostring(state.get(), -1);
	EXPECT_FALSE(subtitles->DebugHasPendingModifications());
}

TEST_F(lua_assfile, processing_complete_transfers_deleted_entries_when_deferred) {
	auto *original_first = &file.Events.front();
	auto const original_first_id = original_first->Id;

	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		line.text = "replaced first"
		subs[1] = line
		subs.delete(2)
	)")) << lua_tostring(state.get(), -1);
	EXPECT_TRUE(subtitles->WillRetireRowBorrows("defer delete"));

	std::vector<std::string> order;
	int committed_first_row = -1;
	agi::signal::Connection commit_conn = file.AddCommitListener([&](int, AssDialogue const *) {
		order.emplace_back("commit");
		committed_first_row = file.Events.front().Row;
	});

	std::vector<std::unique_ptr<AssEntry>> deferred;
	subtitles->ProcessingComplete("defer delete", {
		.retire_row_borrows = [&] { order.emplace_back("retire"); },
		.install_selection = [&] {
			order.emplace_back("install");
			EXPECT_EQ(0, file.Events.front().Row);
		},
		.deferred_deletes = &deferred,
	});
	commit_conn.Disconnect();

	EXPECT_EQ((std::vector<std::string>{"retire", "install", "commit"}), order);
	EXPECT_EQ(0, committed_first_row);
	ASSERT_EQ(2u, deferred.size());
	bool found_original = false;
	for (auto const& entry : deferred) {
		if (entry.get() == original_first) {
			found_original = true;
			auto const *dialogue = static_cast<AssDialogue const *>(entry.get());
			EXPECT_EQ(original_first_id, dialogue->Id);
			EXPECT_EQ("line 0", dialogue->Text.get());
		}
	}
	EXPECT_TRUE(found_original);
	EXPECT_EQ(3u, file.Events.size());
	EXPECT_EQ("replaced first", file.Events.front().Text.get());
	EXPECT_EQ(original_first_id, file.Events.front().Id);

	deferred.clear();
}

TEST_F(lua_assfile, processing_complete_releases_script_reference_and_keeps_deferred_deletes_on_commit_throw) {
	auto *original_first = &file.Events.front();
	auto const original_first_id = original_first->Id;

	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		line.text = "replaced before throw"
		subs[1] = line
	)")) << lua_tostring(state.get(), -1);

	struct CommitFault {};
	agi::signal::Connection fault_conn = file.AddCommitListener([](int, AssDialogue const *) {
		throw CommitFault{};
	});

	std::vector<std::unique_ptr<AssEntry>> deferred;
	bool retired = false;
	bool installed = false;
	EXPECT_THROW(
		subtitles->ProcessingComplete("throw on commit", {
			.retire_row_borrows = [&] { retired = true; },
			.install_selection = [&] { installed = true; },
			.deferred_deletes = &deferred,
		}),
		CommitFault);
	fault_conn.Disconnect();

	EXPECT_TRUE(retired);
	EXPECT_TRUE(installed);
	ASSERT_EQ(1u, deferred.size());
	EXPECT_EQ(original_first, deferred.front().get());
	EXPECT_EQ(original_first_id, static_cast<AssDialogue const *>(deferred.front().get())->Id);
	EXPECT_NE(0, luaL_dostring(state.get(), "return subs[1]"));

	deferred.clear();
}

TEST_F(lua_assfile, failed_first_checkpoint_keeps_later_deletions_in_the_document) {
	auto *first = &file.Events.front();
	auto *second = &*std::next(file.Events.begin());
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		line.text = "first checkpoint"
		subs[1] = line
		aegisub.set_undo_point("replace")
		subs.delete(2)
		subs.append(line)
		aegisub.set_undo_point("delete and append")
	)")) << lua_tostring(state.get(), -1);

	struct CommitFault {};
	int installs = 0;
	agi::signal::Connection fault = file.AddCommitListener([] { throw CommitFault{}; });
	std::vector<std::unique_ptr<AssEntry>> deferred;
	EXPECT_THROW(subtitles->ProcessingComplete("macro", {
		.install_selection = [&] { ++installs; },
		.deferred_deletes = &deferred,
	}), CommitFault);
	fault.Disconnect();
	EXPECT_EQ(1, installs);
	EXPECT_NE(0, luaL_dostring(state.get(), "return subs[1]"));
	subtitles.reset();
	state.reset(); // Dispose the Lua userdata before inspecting the surviving document.
	ASSERT_EQ(4U, file.Events.size());
	EXPECT_EQ("first checkpoint", file.Events.front().Text.get());
	EXPECT_EQ(second, &*std::next(file.Events.begin()));
	ASSERT_EQ(1U, deferred.size());
	EXPECT_EQ(first, deferred.front().get());
}

TEST_F(lua_assfile, rejected_undo_point_does_not_publish_an_empty_snapshot) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		subs.delete(2)
		assert(not pcall(aegisub.set_undo_point, {}))
	)")) << lua_tostring(state.get(), -1);
	ASSERT_EQ(0U, subtitles->DebugPendingCommitCount());
	subtitles->ProcessingComplete("delete");
	EXPECT_EQ(3U, file.Events.size());
}

TEST_F(lua_assfile, rejected_batch_insert_does_not_stage_unlinked_rows) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		assert(not pcall(subs.insert, 2, line, {}))
		assert(#subs == 4)
		aegisub.set_undo_point("rejected insertion")
		subs.insert(2, line)
	)")) << lua_tostring(state.get(), -1);
	int commits = 0;
	agi::signal::Connection observer = file.AddCommitListener([&] { ++commits; });
	subtitles->ProcessingComplete("valid insertion");
	EXPECT_EQ(1, commits);
	ASSERT_EQ(5U, file.Events.size());
	EXPECT_EQ("line 0", std::next(file.Events.begin())->Text.get());
}

TEST_F(lua_assfile, editable_host_reuses_default_until_script_supplies_dialogue) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		subs.deleterange(1, #subs)
		aegisub.set_undo_point("delete all")
		subs.append({class = "info", key = "Title", value = "empty"})
		aegisub.set_undo_point("still empty")
		subs.append(line)
	)")) << lua_tostring(state.get(), -1);
	std::vector<int> ids;
	agi::signal::Connection observer = file.AddCommitListener([&] {
		ASSERT_EQ(1U, file.Events.size());
		ASSERT_EQ(1U, file.Styles.size());
		ids.push_back(file.Events.front().Id);
	});
	subtitles->ProcessingComplete("restore", {.add_default_rows = true});
	ASSERT_EQ(3U, ids.size());
	EXPECT_EQ(ids[0], ids[1]);
	EXPECT_NE(ids[1], ids[2]);
	EXPECT_EQ("line 0", file.Events.front().Text.get());
	EXPECT_EQ("empty", file.GetScriptInfo("Title"));
}
