// Copyright (c) 2006, Niels Martin Hansen
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

/// @file auto4_lua_assfile.cpp
/// @brief Lua 5.1-based scripting engine (interface to subtitle files)
/// @ingroup scripting
///

#include "auto4_lua.h"

#include "ass_dialogue.h"
#include "ass_info.h"
#include "ass_file.h"
#include "ass_karaoke.h"
#include "ass_style.h"
#include "automation/automation_host.h"
#include "automation/automation_lua_runtime.h"
#include "automation/automation_mutation_journal.h"
#include "automation/lua_ass.h"
#include "automation/lua_workspace_run.h"

#include <libaegisub/exception.h>
#include <libaegisub/log.h>
#include <libaegisub/lua/utils.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/string_utils.h>

#include <algorithm>
#include <cassert>
#include <memory>
#include <stdexcept>
#include <utility>

namespace {
	using namespace agi::lua;

	DEFINE_EXCEPTION(BadField, Automation4::MacroRunError);
	BadField bad_field(const char *expected_type, const char *name, const char *line_clasee)
	{
		return BadField(std::string("Invalid or missing field '") + name + "' in '" + line_clasee + "' class subtitle line (expected " + expected_type + ")");
	}

	std::string get_string_field(lua_State *L, const char *name, const char *line_class)
	{
		lua_getfield(L, -1, name);
		if (!lua_isstring(L, -1))
			throw bad_field("string", name, line_class);
		std::string ret(lua_tostring(L, -1));
		lua_pop(L, 1);
		return ret;
	}

	double get_double_field(lua_State *L, const char *name, const char *line_class)
	{
		lua_getfield(L, -1, name);
		if (!lua_isnumber(L, -1))
			throw bad_field("number", name, line_class);
		double ret = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return ret;
	}

	int get_int_field(lua_State *L, const char *name, const char *line_class)
	{
		lua_getfield(L, -1, name);
		if (!lua_isnumber(L, -1))
			throw bad_field("number", name, line_class);
		int ret = lua_tointeger(L, -1);
		lua_pop(L, 1);
		return ret;
	}

	bool get_bool_field(lua_State *L, const char *name, const char *line_class)
	{
		lua_getfield(L, -1, name);
		if (!lua_isboolean(L, -1))
			throw bad_field("boolean", name, line_class);
		bool ret = !!lua_toboolean(L, -1);
		lua_pop(L, 1);
		return ret;
	}

	using namespace Automation4;
	template<int (LuaAssFile::*closure)(lua_State *)>
	int closure_wrapper(lua_State *L)
	{
		return (LuaAssFile::GetObjPointer(L, lua_upvalueindex(1), false)->*closure)(L);
	}

	template<void (LuaAssFile::*closure)(lua_State *), bool allow_expired>
	int closure_wrapper_v(lua_State *L)
	{
		(LuaAssFile::GetObjPointer(L, lua_upvalueindex(1), allow_expired)->*closure)(L);
		return 0;
	}

	int destroy_lua_assfile_userdata(lua_State *L)
	{
		auto *storage = static_cast<std::shared_ptr<LuaAssFile> *>(lua_touserdata(L, 1));
		if (!storage)
			return 0;

		LOG_D("automation/lua") << "Garbage collected LuaAssFile";
		storage->~shared_ptr<LuaAssFile>();
		return 0;
	}

	int modification_mask(AssEntry const *e)
	{
		if (!e) return AssFile::COMMIT_SCRIPTINFO;
		switch (e->Group()) {
			case AssEntryGroup::DIALOGUE: return AssFile::COMMIT_DIAG_ADDREM;
			case AssEntryGroup::STYLE:    return AssFile::COMMIT_STYLES;
			default:                      return AssFile::COMMIT_SCRIPTINFO;
		}
	}

	template<typename T, typename U>
	const T *check_cast_constptr(const U *value) {
		return typeid(const T) == typeid(*value) ? static_cast<const T *>(value) : nullptr;
	}

	AutomationMutationLineSnapshot CaptureMutationLineSnapshot(AssEntry const& entry)
	{
		AutomationMutationLineSnapshot snapshot;
		snapshot.section = entry.GroupHeader();
		if (auto const* info = check_cast_constptr<AssInfo>(&entry)) {
			snapshot.line_class = "info";
			snapshot.raw = info->GetEntryData();
		}
		else if (auto const* style = check_cast_constptr<AssStyle>(&entry)) {
			snapshot.line_class = "style";
			snapshot.raw = style->GetEntryData();
		}
		else if (auto const* dialogue = check_cast_constptr<AssDialogue>(&entry)) {
			snapshot.line_class = "dialogue";
			snapshot.raw = dialogue->GetEntryData();
		}
		return snapshot;
	}
}

namespace Automation4 {
	LuaAssFile::~LuaAssFile() { }

	std::shared_ptr<LuaAssFile> LuaAssFile::Create(lua_State *L, AssFile *ass, bool can_modify, bool can_set_undo)
	{
		auto ass_file = std::shared_ptr<LuaAssFile>(new LuaAssFile(L, ass, can_modify, can_set_undo));

		auto *storage = static_cast<std::shared_ptr<LuaAssFile> *>(
			lua_newuserdata(L, sizeof(std::shared_ptr<LuaAssFile>)));
		new(storage) std::shared_ptr<LuaAssFile>(ass_file);

		lua_createtable(L, 0, 5);
		set_field<closure_wrapper<&LuaAssFile::ObjectIndexRead>>(L, "__index");
		set_field<closure_wrapper_v<&LuaAssFile::ObjectIndexWrite, false>>(L, "__newindex");
		set_field<closure_wrapper<&LuaAssFile::ObjectGetLen>>(L, "__len");
		set_field<destroy_lua_assfile_userdata>(L, "__gc");
		set_field<closure_wrapper<&LuaAssFile::ObjectIPairs>>(L, "__ipairs");
		set_field(L, "__aegisub_debug_type", "LuaAssFile");
		lua_setmetatable(L, -2);
		ass_file->RegisterMiscFunctions();

		return ass_file;
	}

	void LuaAssFile::CheckAllowModify(lua_State *L)
	{
		if (!can_modify)
			error(L, "Attempt to modify subtitles in read-only feature context.");
	}

	void LuaAssFile::CheckBounds(lua_State *L, int idx)
	{
		if (idx <= 0 || idx > (int)lines.size())
			error(L, "Requested out-of-range line from subtitle file: %d", idx);
	}

	void LuaAssFile::AssEntryToLua(lua_State *L, size_t idx)
	{
		const AssEntry *e = lines[idx];
		if (!e)
			e = &ass->Info[idx];

		// Dialogue rows dominate full-file scans. Reserve their fields without
		// allocating a style-sized hash part for every dialogue.
		int fields = 5;
		if (e->Group() == AssEntryGroup::DIALOGUE) {
			fields = 16;
		}
		else if (e->Group() == AssEntryGroup::STYLE) {
			fields = 28;
		}
		lua_createtable(L, 0, fields);
		set_field(L, "section", e->GroupHeader());

		if (auto info = check_cast_constptr<AssInfo>(e)) {
			set_field(L, "raw", info->GetEntryData());
			set_field(L, "key", info->Key());
			set_field(L, "value", info->Value());
			set_field(L, "class", "info");
		}
		else if (auto dia = check_cast_constptr<AssDialogue>(e)) {
			set_field(L, "raw", dia->GetEntryData());
			set_field(L, "comment", dia->Comment);

			set_field(L, "layer", dia->Layer);

			set_field(L, "start_time", dia->Start);
			set_field(L, "end_time", dia->End);

			set_field(L, "style", dia->Style);
			set_field(L, "actor", dia->Actor);
			set_field(L, "effect", dia->Effect);

			set_field(L, "margin_l", dia->Margin[0]);
			set_field(L, "margin_r", dia->Margin[1]);
			set_field(L, "margin_t", dia->Margin[2]);
			set_field(L, "margin_b", dia->Margin[2]);

			set_field(L, "text", dia->Text);

			// create extradata table
			lua_newtable(L);
			for (auto const& ed : ass->GetExtradata(dia->ExtradataIds)) {
				push_value(L, ed.key);
				push_value(L, ed.value);
				lua_settable(L, -3);
			}
			lua_setfield(L, -2, "extra");

			set_field(L, "class", "dialogue");
		}
		else if (auto sty = check_cast_constptr<AssStyle>(e)) {
			set_field(L, "raw", sty->GetEntryData());
			set_field(L, "name", sty->name);

			set_field(L, "fontname", sty->font);
			set_field(L, "fontsize", sty->fontsize);

			set_field(L, "color1", sty->primary.GetAssStyleFormatted() + "&");
			set_field(L, "color2", sty->secondary.GetAssStyleFormatted() + "&");
			set_field(L, "color3", sty->outline.GetAssStyleFormatted() + "&");
			set_field(L, "color4", sty->shadow.GetAssStyleFormatted() + "&");

			set_field(L, "bold", sty->bold);
			set_field(L, "italic", sty->italic);
			set_field(L, "underline", sty->underline);
			set_field(L, "strikeout", sty->strikeout);

			set_field(L, "scale_x", sty->scalex);
			set_field(L, "scale_y", sty->scaley);

			set_field(L, "spacing", sty->spacing);

			set_field(L, "angle", sty->angle);

			set_field(L, "borderstyle", sty->borderstyle);
			set_field(L, "outline", sty->outline_w);
			set_field(L, "shadow", sty->shadow_w);

			set_field(L, "align", sty->alignment);

			set_field(L, "margin_l", sty->Margin[0]);
			set_field(L, "margin_r", sty->Margin[1]);
			set_field(L, "margin_t", sty->Margin[2]);
			set_field(L, "margin_b", sty->Margin[2]);

			set_field(L, "encoding", sty->encoding);

			set_field(L, "relative_to", 2);// From STS.h: "0: window, 1: video, 2: undefined (~window)"

			set_field(L, "class", "style");
		}
		else {
			assert(false);
		}
	}

	void LuaAssFile::ReadStyleFields(lua_State *L, AssStyle& style)
	{
		style.name = get_string_field(L, "name", "style");
		style.font = get_string_field(L, "fontname", "style");
		style.fontsize = get_double_field(L, "fontsize", "style");
		style.primary = get_string_field(L, "color1", "style");
		style.secondary = get_string_field(L, "color2", "style");
		style.outline = get_string_field(L, "color3", "style");
		style.shadow = get_string_field(L, "color4", "style");
		style.bold = get_bool_field(L, "bold", "style");
		style.italic = get_bool_field(L, "italic", "style");
		style.underline = get_bool_field(L, "underline", "style");
		style.strikeout = get_bool_field(L, "strikeout", "style");
		style.scalex = get_double_field(L, "scale_x", "style");
		style.scaley = get_double_field(L, "scale_y", "style");
		style.spacing = get_double_field(L, "spacing", "style");
		style.angle = get_double_field(L, "angle", "style");
		style.borderstyle = get_int_field(L, "borderstyle", "style");
		style.outline_w = get_double_field(L, "outline", "style");
		style.shadow_w = get_double_field(L, "shadow", "style");
		style.alignment = get_int_field(L, "align", "style");
		style.Margin[0] = get_int_field(L, "margin_l", "style");
		style.Margin[1] = get_int_field(L, "margin_r", "style");
		style.Margin[2] = get_int_field(L, "margin_t", "style");
		style.encoding = get_int_field(L, "encoding", "style");
	}

	std::unique_ptr<AssEntry> LuaAssFile::LuaToAssEntry(lua_State *L, AssFile *ass)
	{
		// assume an assentry table is on the top of the stack
		// convert it to a real AssEntry object, and pop the table from the stack

		if (!lua_istable(L, -1))
			error(L, "Can't convert a non-table value to AssEntry");

		lua_getfield(L, -1, "class");
		if (!lua_isstring(L, -1))
			error(L, "Table lacks 'class' field, can't convert to AssEntry");

		std::string lclass(lua_tostring(L, -1));
		agi::util::strings::to_lower_inplace(lclass);
		lua_pop(L, 1);

		std::unique_ptr<AssEntry> result;
		if (lclass == "info")
			result = agi::make_unique<AssInfo>(get_string_field(L, "key", "info"), get_string_field(L, "value", "info"));
		else if (lclass == "style") {
			auto sty = new AssStyle;
			result.reset(sty);
			ReadStyleFields(L, *sty);
			sty->UpdateData();
		}
		else if (lclass == "dialogue") {
			assert(ass != 0); // since we need AssFile::AddExtradata
			auto dia = new AssDialogue;
			result.reset(dia);

			dia->Comment = get_bool_field(L, "comment", "dialogue");
			dia->Layer = get_int_field(L, "layer", "dialogue");
			dia->Start = get_int_field(L, "start_time", "dialogue");
			dia->End = get_int_field(L, "end_time", "dialogue");
			dia->Style = get_string_field(L, "style", "dialogue");
			dia->Actor = get_string_field(L, "actor", "dialogue");
			dia->Margin[0] = get_int_field(L, "margin_l", "dialogue");
			dia->Margin[1] = get_int_field(L, "margin_r", "dialogue");
			dia->Margin[2] = get_int_field(L, "margin_t", "dialogue");
			dia->Effect = get_string_field(L, "effect", "dialogue");
			dia->Text = get_string_field(L, "text", "dialogue");

			std::vector<uint32_t> new_ids;

			lua_getfield(L, -1, "extra");
			auto type = lua_type(L, -1);
			if (type == LUA_TTABLE) {
				lua_for_each(L, [&] {
					if (lua_type(L, -2) != LUA_TSTRING) return;
					new_ids.push_back(ass->AddExtradata(
						get_string_or_default(L, -2),
						get_string_or_default(L, -1)));
				});
				std::sort(begin(new_ids), end(new_ids));
				dia->ExtradataIds = std::move(new_ids);
			}
			else if (type != LUA_TNIL) {
				error(L, "dialogue extradata must be a table");
			}
		}
		else {
			error(L, "Found line with unknown class: %s", lclass.c_str());
			return nullptr;
		}

		return result;
	}

	int LuaAssFile::ObjectIndexRead(lua_State *L)
	{
		switch (lua_type(L, 2)) {
			case LUA_TNUMBER:
			{
				// read an indexed AssEntry
				int idx = lua_tointeger(L, 2);
				CheckBounds(L, idx);
				AssEntryToLua(L, idx - 1);
				return 1;
			}

			case LUA_TSTRING:
			{
				// either return n or a function doing further stuff
				const char *idx = lua_tostring(L, 2);

				if (strcmp(idx, "n") == 0) {
					// get number of items
					lua_pushnumber(L, lines.size());
					return 1;
				}

				lua_pushvalue(L, 1);
				if (strcmp(idx, "delete") == 0) {
					lua_pushcclosure(L, closure_wrapper_v<&LuaAssFile::ObjectDelete, false>, 1);
				}
				else if (strcmp(idx, "deleterange") == 0) {
					lua_pushcclosure(L, closure_wrapper_v<&LuaAssFile::ObjectDeleteRange, false>, 1);
				}
				else if (strcmp(idx, "insert") == 0) {
					lua_pushcclosure(L, closure_wrapper_v<&LuaAssFile::ObjectInsert, false>, 1);
				}
				else if (strcmp(idx, "append") == 0) {
					lua_pushcclosure(L, closure_wrapper_v<&LuaAssFile::ObjectAppend, false>, 1);
				}
				else if (strcmp(idx, "ass_measure") == 0) {
					lua_pushcclosure(L, exception_wrapper<closure_wrapper<&LuaAssFile::LuaAssMeasure>>, 1);
				}
				else if (strcmp(idx, "ass_measure_batch") == 0) {
					lua_pushcclosure(L, exception_wrapper<closure_wrapper<&LuaAssFile::LuaAssMeasureBatch>>, 1);
				}
				else if (strcmp(idx, "ass_query") == 0) {
					lua_pushcclosure(L, exception_wrapper<closure_wrapper<&LuaAssFile::LuaAssQuery>>, 1);
				}
				else if (strcmp(idx, "ass_query_batch") == 0) {
					lua_pushcclosure(L, exception_wrapper<closure_wrapper<&LuaAssFile::LuaAssQueryBatch>>, 1);
				}
				else if (strcmp(idx, "ass_impact") == 0) {
					lua_pushcclosure(L, exception_wrapper<closure_wrapper<&LuaAssFile::LuaAssImpact>>, 1);
				}
				else if (strcmp(idx, "ass_references") == 0) {
					lua_pushcclosure(L, exception_wrapper<closure_wrapper<&LuaAssFile::LuaAssReferences>>, 1);
				}
				else if (strcmp(idx, "ass_check") == 0) {
					lua_pushcclosure(L, exception_wrapper<closure_wrapper<&LuaAssFile::LuaAssCheck>>, 1);
				}
				else if (strcmp(idx, "ass_preview") == 0) {
					lua_pushcclosure(L, exception_wrapper<closure_wrapper<&LuaAssFile::LuaAssPreview>>, 1);
				}
				else if (strcmp(idx, "script_resolution") == 0) {
					lua_pushcclosure(L, closure_wrapper<&LuaAssFile::LuaGetScriptResolution>, 1);
				}
				else {
					// idiot
					lua_pop(L, 1);
					return error(L, "Invalid indexing in Subtitle File object: '%s'", idx);
				}

				return 1;
			}

			default:
				// crap, user is stupid!
				return error(L, "Attempt to index a Subtitle File object with value of type '%s'.", lua_typename(L, lua_type(L, 2)));
		}

		return 0;
	}

	void LuaAssFile::InitScriptInfoIfNeeded()
	{
		if (script_info_copied) return;
		size_t i = 0;
		for (auto const& info : ass->Info) {
			// Just in case an insane user inserted non-info lines into the
			// script info section...
			while (lines[i]) ++i;
			info_entries.emplace_back(agi::make_unique<AssInfo>(info));
			lines[i++] = info_entries.back().get();
		}
		script_info_copied = true;
	}

	void LuaAssFile::QueueLineForDeletion(size_t idx)
	{
		if (!lines[idx] || lines[idx]->Group() == AssEntryGroup::INFO)
			InitScriptInfoIfNeeded();
		else
			changes.removed.push_back(lines[idx]);
	}

	AssEntry *LuaAssFile::StageLine(std::unique_ptr<AssEntry> entry)
	{
		if (entry->Group() == AssEntryGroup::INFO) {
			InitScriptInfoIfNeeded();
			return info_entries.emplace_back(std::move(entry)).get();
		}
		return changes.added.emplace_back(std::move(entry)).get();
	}

	void LuaAssFile::ObjectIndexWrite(lua_State *L)
	{
		// instead of implementing everything twice, just call the other modification-functions from here
		// after modifying the stack to match their expectations

		CheckAllowModify(L);

		int n = check_int(L, 2);
		if (n < 0) {
			// insert line so new index is n
			lua_remove(L, 1);
			lua_pushinteger(L, -n);
			lua_replace(L, 1);
			ObjectInsert(L);
		}
		else if (n == 0) {
			// append line to list
			lua_remove(L, 1);
			lua_remove(L, 1);
			ObjectAppend(L);
		}
		else {
			// replace line at index n or delete
			if (!lua_isnil(L, 3)) {
				CheckBounds(L, n);
				AutomationMutationLineSnapshot before_line;
				if (mutation_journal) {
					auto const *current = lines[n - 1] != nullptr ? lines[n - 1] : &ass->Info[n - 1];
					before_line = CaptureMutationLineSnapshot(*current);
				}
				auto e = LuaToAssEntry(L, ass);
				auto const *previous = lines[n - 1];
				if (previous && previous->Group() == AssEntryGroup::DIALOGUE && e->Group() == AssEntryGroup::DIALOGUE) {
					// Updating subs[n] replaces the object, not the document line.
					// Keep the identity used by folding and selection restoration.
					static_cast<AssDialogue *>(e.get())->Id = static_cast<AssDialogue const *>(previous)->Id;
				}
				modification_type |= modification_mask(previous) | modification_mask(e.get());
				QueueLineForDeletion(n - 1);
				lines[n - 1] = StageLine(std::move(e));
				if (mutation_journal) {
					mutation_journal->RecordReplace(n, std::move(before_line), CaptureMutationLineSnapshot(*lines[n - 1]));
				}
			}
			else {
				// Keep only the index from (subs, index, nil) for ObjectDelete.
				lua_pop(L, 1);
				lua_remove(L, 1);
				ObjectDelete(L);
			}
		}
	}

	int LuaAssFile::ObjectGetLen(lua_State *L)
	{
		lua_pushnumber(L, lines.size());
		return 1;
	}

	void LuaAssFile::ObjectDelete(lua_State *L)
	{
		CheckAllowModify(L);

		// get number of items to delete
		int itemcount = lua_gettop(L);
		if (itemcount == 0) return;

		std::vector<size_t> ids;
		if (itemcount == 1 && lua_istable(L, 1)) {
			lua_pushvalue(L, 1);
			lua_for_each(L, [&] {
				size_t n = check_uint(L, -1);
				argcheck(L, n > 0 && n <= lines.size(), 1, "Out of range line index");
				ids.push_back(n - 1);
			});
		}
		else {
			ids.reserve(itemcount);
			while (itemcount > 0) {
				size_t n = check_uint(L, itemcount);
				argcheck(L, n > 0 && n <= lines.size(), itemcount, "Out of range line index");
				ids.push_back(n - 1);
				--itemcount;
			}
		}

		std::ranges::sort(ids);
		ids.erase(std::ranges::unique(ids).begin(), ids.end());

		std::vector<int> removed_indices;
		std::vector<AutomationMutationLineSnapshot> removed_lines;
		size_t id_idx = 0, out = 0;
		for (size_t i = 0; i < lines.size(); ++i) {
			if (id_idx < ids.size() && ids[id_idx] == i) {
				auto const* current = lines[i] ? lines[i] : static_cast<AssEntry const*>(&ass->Info[i]);
				modification_type |= modification_mask(current);
				if (mutation_journal) {
					removed_indices.push_back(static_cast<int>(i + 1));
					removed_lines.push_back(CaptureMutationLineSnapshot(*current));
				}
				QueueLineForDeletion(i);
				++id_idx;
			}
			else {
				lines[out++] = lines[i];
			}
		}

		lines.erase(lines.begin() + out, lines.end());
		if (mutation_journal && !removed_indices.empty())
			mutation_journal->RecordDelete(std::move(removed_indices), std::move(removed_lines));
	}

	void LuaAssFile::ObjectDeleteRange(lua_State *L)
	{
		CheckAllowModify(L);

		size_t a = std::max<size_t>(check_uint(L, 1), 1) - 1;
		size_t b = std::min<size_t>(check_uint(L, 2), lines.size());

		if (a >= b) return;

		std::vector<AutomationMutationLineSnapshot> removed_lines;
		if (mutation_journal) {
			removed_lines.reserve(b - a);
		}
		for (size_t i = a; i < b; ++i) {
			auto const* current = lines[i] ? lines[i] : static_cast<AssEntry const*>(&ass->Info[i]);
			modification_type |= modification_mask(current);
			if (mutation_journal) {
				removed_lines.push_back(CaptureMutationLineSnapshot(*current));
			}
			QueueLineForDeletion(i);
		}

		lines.erase(lines.begin() + a, lines.begin() + b);
		if (mutation_journal)
			mutation_journal->RecordDeleteRange(static_cast<int>(a + 1), static_cast<int>(b), std::move(removed_lines));
	}

	void LuaAssFile::ObjectAppend(lua_State *L)
	{
		CheckAllowModify(L);

		int n = lua_gettop(L);
		std::vector<int> appended_indices;
		std::vector<AutomationMutationLineSnapshot> appended_lines;

		for (int i = 1; i <= n; i++) {
			lua_pushvalue(L, i);
			auto e = LuaToAssEntry(L, ass);
			modification_type |= modification_mask(e.get());

			// Append after the last row of this group, or at EOF for a new group.
			auto const group = e->Group();
			auto insert_at = lines.size();
			while (insert_at > 0) {
				auto *previous = lines[insert_at - 1];
				if ((previous != nullptr ? previous->Group() : AssEntryGroup::INFO) == group) {
					break;
				}
				--insert_at;
			}
			if (insert_at == 0) {
				insert_at = lines.size();
			}
			if (mutation_journal) {
				appended_indices.push_back(static_cast<int>(insert_at + 1));
				appended_lines.push_back(CaptureMutationLineSnapshot(*e));
			}
			lines.insert(lines.begin() + insert_at, StageLine(std::move(e)));
		}

		if (mutation_journal && !appended_indices.empty())
			mutation_journal->RecordAppend(std::move(appended_indices), std::move(appended_lines));
	}

	void LuaAssFile::ObjectInsert(lua_State *L)
	{
		CheckAllowModify(L);

		size_t before = check_uint(L, 1);

		// + 1 to allow appending at the end of the file
		argcheck(L, before > 0 && before <= lines.size() + 1, 1,
			"Out of range line index");

		if (before == lines.size() + 1) {
			lua_remove(L, 1);
			ObjectAppend(L);
			return;
		}

		int n = lua_gettop(L);
		// A script may catch a conversion error and continue. Keep the whole
		// batch local until every argument can be inserted into the snapshot.
		std::vector<std::unique_ptr<AssEntry>> entries;
		std::vector<AutomationMutationLineSnapshot> inserted_lines;
		entries.reserve(n - 1);
		if (mutation_journal) {
			inserted_lines.reserve(n - 1);
		}
		for (int i = 2; i <= n; i++) {
			lua_pushvalue(L, i);
			auto& entry = entries.emplace_back(LuaToAssEntry(L, ass));
			if (mutation_journal) {
				inserted_lines.push_back(CaptureMutationLineSnapshot(*entry));
			}
			lua_pop(L, 1);
		}

		std::vector<AssEntry *> new_entries;
		new_entries.reserve(entries.size());
		for (auto& entry : entries) {
			modification_type |= modification_mask(entry.get());
			new_entries.push_back(StageLine(std::move(entry)));
		}
		lines.insert(lines.begin() + before - 1, new_entries.begin(), new_entries.end());
		if (mutation_journal && !inserted_lines.empty()) {
			std::vector<int> inserted_indices;
			inserted_indices.reserve(inserted_lines.size());
			for (size_t i = 0; i < inserted_lines.size(); ++i)
				inserted_indices.push_back(static_cast<int>(before + i));
			mutation_journal->RecordInsert(std::move(inserted_indices), std::move(inserted_lines));
		}
	}

	int LuaAssFile::ObjectIPairs(lua_State *L)
	{
		lua_pushvalue(L, lua_upvalueindex(1)); // push 'this' as userdata
		lua_pushcclosure(L, closure_wrapper<&LuaAssFile::IterNext>, 1);
		lua_pushnil(L);
		push_value(L, 0);
		return 3;
	}

	int LuaAssFile::IterNext(lua_State *L)
	{
		size_t i = check_uint(L, 2);
		if (i >= lines.size()) {
			lua_pushnil(L);
			return 1;
		}

		push_value(L, i + 1);
		AssEntryToLua(L, i);
		return 2;
	}

	int LuaAssFile::LuaParseKaraokeData(lua_State *L)
	{
		auto e = LuaToAssEntry(L, ass);
		auto dia = check_cast_constptr<AssDialogue>(e.get());
		argcheck(L, !!dia, 1, "Subtitle line must be a dialogue line");

		int idx = 0;

		// 2.1.x stored everything before the first syllable at index zero
		// There's no longer any such thing with the new parser, but scripts
		// may rely on kara[0] existing so add an empty syllable
		lua_createtable(L, 0, 6);
		set_field(L, "duration", 0);
		set_field(L, "start_time", 0);
		set_field(L, "end_time", 0);
		set_field(L, "tag", "");
		set_field(L, "text", "");
		set_field(L, "text_stripped", "");
		lua_rawseti(L, -2, idx++);

		AssKaraoke kara(dia, false, false);
		for (auto const& syl : kara) {
			lua_createtable(L, 0, 6);
			set_field(L, "duration", syl.duration);
			set_field(L, "start_time", syl.start_time - dia->Start);
			set_field(L, "end_time", syl.start_time + syl.duration - dia->Start);
			set_field(L, "tag", syl.tag_type);
			set_field(L, "text", syl.GetText(false));
			set_field(L, "text_stripped", syl.text);
			lua_rawseti(L, -2, idx++);
		}

		return 1;
	}

	int LuaAssFile::LuaGetScriptResolution(lua_State *L)
	{
		int w, h;
		ass->GetResolution(ScriptResolutionType::PlayRes, w, h);
		push_value(L, w);
		push_value(L, h);
		return 2;
	}

	void LuaAssFile::LuaSetUndoPoint(lua_State *L)
	{
		if (!can_set_undo)
			error(L, "Attempt to set an undo point in a context where it makes no sense to do so.");

		if (modification_type) {
			auto description = check_string(L, 1);
			auto& checkpoint = pending_commits.emplace_back(std::move(description), modification_type, lines, RowChanges{});
			checkpoint.changes = std::exchange(changes, {});
			if (mutation_journal)
				mutation_journal->RecordUndoPoint(checkpoint.message, modification_type, static_cast<int>(lines.size()));
			modification_type = 0;
		}
	}

	LuaAssFile *LuaAssFile::GetObjPointer(lua_State *L, int idx, bool allow_expired)
	{
		assert(lua_type(L, idx) == LUA_TUSERDATA);
		auto *storage = static_cast<std::shared_ptr<LuaAssFile> *>(lua_touserdata(L, idx));
		auto *laf = storage ? storage->get() : nullptr;
		if (!laf)
			error(L, "Subtitles object is no longer valid");
		if (!allow_expired && !laf->script_reference_active)
			error(L, "Subtitles object is no longer valid");
		return laf;
	}

	size_t LuaAssFile::DebugInfoCount() const
	{
		size_t count = 0;
		for (auto const* line : lines) {
			if (!line)
				++count;
		}
		return count;
	}

	size_t LuaAssFile::DebugStyleCount() const
	{
		size_t count = 0;
		for (auto const* line : lines) {
			if (line && line->Group() == AssEntryGroup::STYLE)
				++count;
		}
		return count;
	}

	size_t LuaAssFile::DebugDialogueCount() const
	{
		size_t count = 0;
		for (auto const* line : lines) {
			if (line && line->Group() == AssEntryGroup::DIALOGUE)
				++count;
		}
		return count;
	}

	bool LuaAssFile::DebugTryPushLineAsLua(lua_State *L, size_t automation_row)
	{
		if (automation_row == 0 || automation_row > lines.size())
			return false;
		AssEntryToLua(L, automation_row - 1);
		return true;
	}

	size_t LuaAssFile::PendingRemovalCount() const noexcept
	{
		size_t count = changes.removed.size();
		for (auto const& pc : pending_commits) {
			count += pc.changes.removed.size();
		}
		return count;
	}

	bool LuaAssFile::WillRetireRowBorrows(std::string const& undo_description) const noexcept
	{
		bool const commit_final = modification_type != 0 && can_set_undo && !undo_description.empty();
		return (!pending_commits.empty() || commit_final) && PendingRemovalCount() != 0;
	}

	// The editable host needs these rows before selection and folding are prepared.
	// Reuse a placeholder across empty checkpoints without changing Lua row numbers.
	template<typename T>
	int LuaAssFile::RowChanges::EnsureDefaultRow(std::vector<AssEntry *>& snapshot, T *&placeholder, AssEntryGroup group)
	{
		if (std::ranges::any_of(snapshot, [group](auto *line) { return line != nullptr && line->Group() == group; })) {
			if (placeholder != nullptr) {
				removed.push_back(std::exchange(placeholder, nullptr));
			}
			return 0;
		}

		int type = 0;
		if (!placeholder) {
			auto row = std::make_unique<T>();
			placeholder = row.get();
			added.push_back(std::move(row));
			type = modification_mask(placeholder);
		}
		snapshot.push_back(placeholder);
		return type;
	}

	void LuaAssFile::RowChanges::Install(AssFile& file, std::vector<AssEntry *> const& snapshot,
										  std::vector<std::unique_ptr<AssEntry>>& displaced) noexcept
	{
		file.Styles.clear();
		file.Events.clear();
		int row = 0;
		for (auto *line : snapshot) {
			if (line == nullptr) {
				continue;
			}
			if (line->Group() == AssEntryGroup::STYLE) {
				file.Styles.push_back(*static_cast<AssStyle *>(line));
			}
			else if (line->Group() == AssEntryGroup::DIALOGUE) {
				auto *dialogue = static_cast<AssDialogue *>(line);
				dialogue->Row = row++;
				file.Events.push_back(*dialogue);
			}
		}
		// An entry added and then removed in one checkpoint goes straight to
		// displaced. Only rows removed by this checkpoint can change owners.
		assert(displaced.capacity() - displaced.size() >= removed.size());
		for (auto& entry : added) {
			entry.release();
		}
		for (auto *entry : removed) {
			displaced.emplace_back(entry);
		}
	}

	std::vector<AssEntry *> LuaAssFile::ProcessingComplete(
		std::string const& undo_description,
		ProcessingHooks hooks)
	{
		auto release_reference = agi::make_scope_exit([this] { ReleaseScriptReference(); });
		std::vector<std::unique_ptr<AssEntry>> local_deletes;
		auto& displaced = hooks.deferred_deletes != nullptr ? *hooks.deferred_deletes : local_deletes;
		// A later checkpoint may displace the host's two synthetic rows.
		displaced.reserve(displaced.size() + PendingRemovalCount() + (hooks.add_default_rows ? 2 * pending_commits.size() : 0));
		AssDialogue *default_dialogue = nullptr;
		AssStyle *default_style = nullptr;

		auto apply = [&](std::vector<AssEntry *>& snapshot, RowChanges& edits, int type,
						 std::string const& message, bool commit, bool final) {
			int const script_line_count = static_cast<int>(snapshot.size());
			if (hooks.add_default_rows && commit) {
				type |= edits.EnsureDefaultRow(snapshot, default_style, AssEntryGroup::STYLE);
				type |= edits.EnsureDefaultRow(snapshot, default_dialogue, AssEntryGroup::DIALOGUE);
			}

			std::vector<AssInfo> new_info;
			if (type & AssFile::COMMIT_SCRIPTINFO) {
				for (auto *line : snapshot) {
					if (line != nullptr && line->Group() == AssEntryGroup::INFO) {
						new_info.push_back(*static_cast<AssInfo *>(line));
					}
				}
			}
			if (hooks.prepare_selection) {
				hooks.prepare_selection(snapshot, final);
			}
			if (hooks.retire_row_borrows && !edits.removed.empty()) {
				hooks.retire_row_borrows();
			}

			// No allocation or publication until the document owns all linked
			// rows and the selection belongs to this exact checkpoint.
			if (type & AssFile::COMMIT_SCRIPTINFO) {
				ass->Info.swap(new_info);
			}
			edits.Install(*ass, snapshot, displaced);
			if (hooks.install_selection) {
				hooks.install_selection();
			}

			if (commit) {
				if (mutation_journal) {
					mutation_journal->RecordCommit(message, type, script_line_count, true);
				}
				ass->Commit(message, type);
			}
			else if (mutation_journal) {
				mutation_journal->RecordApply(type, script_line_count);
			}
		};

		for (auto& pc : pending_commits) {
			bool const final = modification_type == 0 && &pc == &pending_commits.back();
			apply(pc.lines, pc.changes, pc.modification_type, pc.message, true, final);
		}
		if (modification_type != 0) {
			apply(lines, changes, modification_type, undo_description, can_set_undo && !undo_description.empty(), true);
		}
		else if (pending_commits.empty()) {
			if (hooks.prepare_selection) {
				hooks.prepare_selection(lines, true);
			}
			if (hooks.install_selection) {
				hooks.install_selection();
			}
		}
		return std::move(lines);
	}

	void LuaAssFile::Cancel()
	{
		if (mutation_journal)
			mutation_journal->RecordCancel(
				static_cast<int>(pending_commits.size()),
				static_cast<int>(PendingRemovalCount() + info_entries.size()),
				modification_type);
		ReleaseScriptReference();
	}

	void LuaAssFile::ReleaseScriptReference()
	{
		if (!script_reference_active)
			return;
		script_reference_active = false;
	}

	void LuaAssFile::RegisterMiscFunctions()
	{
		// register misc functions
		lua_getglobal(L, "aegisub");
		set_field<closure_wrapper<&LuaAssFile::LuaParseKaraokeData>>(L, "parse_karaoke_data");
		set_field<closure_wrapper_v<&LuaAssFile::LuaSetUndoPoint, false>>(L, "set_undo_point");
		set_field<closure_wrapper<&LuaAssFile::LuaWorkspaceSourceIdentity>>(L, "__workspace_source_identity");
		set_field<closure_wrapper<&LuaAssFile::LuaWorkspaceCodeSource>>(L, "__workspace_code_source");
		lua_pop(L, 1); // pop "aegisub" table
	}

	void LuaAssFile::CaptureLanguageRow(lua_State *L, AssFile& file, int index) {
		CheckBounds(L, index);
		auto entry = lines[index - 1];
		auto row = entry ? check_cast_constptr<AssDialogue>(entry) : nullptr;
		if (!row) throw std::invalid_argument("expected_dialogue");
		CaptureLanguageDefinitions(file);
		file.Events.push_back(*new AssDialogue(static_cast<AssDialogueBase const&>(*row)));
	}

	void LuaAssFile::CaptureLanguageDefinitions(AssFile& file) const {
		// Use the script's pending definitions, including replaced styles and headers.
		if (!script_info_copied) file.Info = ass->Info;
		for (auto line : lines) {
			if (!line) continue;
			if (auto info = check_cast_constptr<AssInfo>(line))
				file.Info.push_back(*info);
			else if (auto style = check_cast_constptr<AssStyle>(line))
				file.Styles.push_back(*new AssStyle(*style));
		}
	}

	int LuaAssFile::LuaAssQueryBatch(lua_State *L) {
		AssFile file;
		CaptureLanguageDefinitions(file);
		return AssQueryBatch(L, file, lines);
	}

	int LuaAssFile::LuaAssQuery(lua_State *L) {
		AssFile file;
		CaptureLanguageRow(L, file, LanguageInteger(L, 1));
		return AssQuery(L, file);
	}

	int LuaAssFile::LuaAssImpact(lua_State *L) {
		AssFile file;
		CaptureLanguageRow(L, file, LanguageInteger(L, 1));
		return AssImpact(L, file);
	}

	int LuaAssFile::LuaAssReferences(lua_State *L) {
		AssFile file;
		CaptureLanguageDefinitions(file);
		return AssReferences(L, file, lines);
	}

	int LuaAssFile::LuaAssCheck(lua_State *L) {
		if (!can_modify) {
			return AssCheck(L, nullptr);
		}
		AssFile file;
		CaptureLanguageRow(L, file, LanguageInteger(L, 1));
		return AssCheck(L, &file);
	}

	int LuaAssFile::LuaAssPreview(lua_State *L) {
		CheckAllowModify(L);
		AssFile file;
		CaptureLanguageRow(L, file, LanguageInteger(L, 1));
		return AssPreview(L, file);
	}

	int LuaAssFile::LuaWorkspaceSourceIdentity(lua_State *L) {
		auto request = LuaGetWorkspaceRunRequest(L);
		if (!request)
			return 0;
		int index = luaL_checkinteger(L, 1);
		CheckBounds(L, index);
		auto *entry = lines[index - 1];
		auto *line = entry ? check_cast_constptr<AssDialogue>(entry) : nullptr;
		if (!line)
			throw AutomationError("Workspace template source is not a dialogue line");
		auto identity = request->source_override
							? "aegisub://lua/" + std::to_string(request->source_override->document_generation) + "/" + std::to_string(line->Id)
							: "aegisub://lua/invocation/" + std::to_string(request->invocation_id) + "/" + std::to_string(line->Id);
		push_value(L, identity);
		return 1;
	}

	int LuaAssFile::LuaWorkspaceCodeSource(lua_State *L) {
		auto request = LuaGetWorkspaceRunRequest(L);
		if (!request)
			return 0;
		LuaWorkspaceSourceIdentity(L);
		auto identity = get_string(L, -1);
		lua_pop(L, 1);
		auto *line = check_cast_constptr<AssDialogue>(lines[lua_tointeger(L, 1) - 1]);
		LuaWorkspaceSource source;
		if (request->source_override && line->Id == request->source_override->dialogue_id) {
			source = request->source_override->source;
			workspace_override_applied = true;
		}
		else {
			source = {
				.uri = MakeLuaWorkspaceSourceUri(request->invocation_id, identity, 0),
				.source_identity = identity,
				.display_name = "Code line ID " + std::to_string(line->Id),
				.text = line->Text.get()};
		}
		auto recorded = request->sources->Register(std::move(source));
		push_value(L, recorded->text);
		push_value(L, "=" + recorded->uri);
		return 2;
	}

	LuaAssFile::LuaAssFile(lua_State *L, AssFile *ass, bool can_modify, bool can_set_undo)
	: ass(ass)
	, L(L)
	, can_modify(can_modify)
	, can_set_undo(can_set_undo)
	{
		automation_host = LuaGetAutomationHostShared(L);
		if (automation_host)
			mutation_journal = automation_host->GetMutationJournal();

		// for (auto& line : ass->Info) lines.push_back(nullptr);
		lines.insert(lines.end(), ass->Info.size(), nullptr);
		for (auto& line : ass->Styles)
			lines.push_back(&line);
		for (auto& line : ass->Events)
			lines.push_back(&line);
	}
}
