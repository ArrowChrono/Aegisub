// Copyright (c) 2006, 2007, Niels Martin Hansen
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

/// @file auto4_lua.cpp
/// @brief Lua 5.1-based scripting engine
/// @ingroup scripting
///

#include "auto4_lua.h"

#include "automation/automation_error.h"
#include "automation/automation_features.h"
#include "automation/automation_runtime_services.h"
#include "automation/engine/automation_script_instance.h"

#include "ass_compat.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "automation/automation_edit_box_request_policy.h"
#include "automation/automation_debug_session.h"
#include "automation/automation_debug_service.h"
#include "automation/automation_invocation_observer.h"
#include "automation/automation_lua_debug_backend.h"
#include "automation/automation_lua_runtime.h"
#include "automation/automation_text_extents.h"
#include "automation/lua_ass.h"
#include "automation/lua_workspace_run.h"
#include "automation/lua_source_tools.h"
#include "automation/karaoke_line_classifier.h"
#include "auto4_lua_factory.h"
#include "options.h"

#include <libaegisub/fs.h>
#include <libaegisub/format.h>
#include <libaegisub/log.h>
#include <libaegisub/lua/ffi.h>
#include <libaegisub/lua/modules.h>
#include <libaegisub/lua/script_reader.h>
#include <libaegisub/lua/utils.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/split.h>
#include <libaegisub/string_utils.h>

extern "C" {
#include <luajit.h>
}

#include <algorithm>
#include <cassert>
#include <exception>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>

using namespace agi::lua;
using namespace Automation4;

namespace {
	thread_local std::shared_ptr<LuaWorkspaceRunRequest const> workspace_load_request;

	constexpr char kTemplateDebugEnabledRegistryKey[] = "automation_template_debug_enabled";
	constexpr char kEditBoxRequestRegistryKey[] = "automation_edit_box_request";
	constexpr char kWorkspaceJitPreparingRegistryKey[] = "automation_workspace_jit_preparing";
	constexpr char kWorkspaceJitDesiredModeRegistryKey[] = "automation_workspace_jit_desired_mode";

	struct PendingEditBoxRequest {
		bool requested = false;
		bool focus = false;
		bool has_cursor = false;
		int character_index = 0;
		bool after = false;
		bool has_selection = false;
		int selection_start = 0;
		int selection_stop = 0;
	};

	int lua_workspace_jit_mode(lua_State *L) {
		int nargs = lua_gettop(L);
		lua_getfield(L, LUA_REGISTRYINDEX, kWorkspaceJitPreparingRegistryKey);
		bool preparing = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (preparing && (nargs == 0 || lua_isnil(L, 1))) {
			lua_pushvalue(L, lua_upvalueindex(2));
			lua_setfield(L, LUA_REGISTRYINDEX, kWorkspaceJitDesiredModeRegistryKey);
			return 0;
		}

		return lua_tocfunction(L, lua_upvalueindex(1))(L);
	}

	AutomationRuntimeServices& get_services(lua_State *L) {
		lua_getfield(L, LUA_REGISTRYINDEX, "automation_runtime_services");
		auto *services = static_cast<AutomationRuntimeServices *>(lua_touserdata(L, -1));
		lua_pop(L, 1);
		return *services;
	}

	AutomationHost *get_host(lua_State *L)
	{
		return LuaGetAutomationHost(L);
	}

	void ensure_edit_box_request_table(lua_State *L)
	{
		lua_getfield(L, LUA_REGISTRYINDEX, kEditBoxRequestRegistryKey);
		if (lua_istable(L, -1))
			return;

		lua_pop(L, 1);
		lua_createtable(L, 0, 4);
		lua_pushvalue(L, -1);
		lua_setfield(L, LUA_REGISTRYINDEX, kEditBoxRequestRegistryKey);
	}

	void clear_pending_edit_box_request(lua_State *L)
	{
		lua_pushnil(L);
		lua_setfield(L, LUA_REGISTRYINDEX, kEditBoxRequestRegistryKey);
	}

	bool table_bool_field(lua_State *L, int index, char const* field)
	{
		lua_getfield(L, index, field);
		bool value = !!lua_toboolean(L, -1);
		lua_pop(L, 1);
		return value;
	}

	int table_int_field(lua_State *L, int index, char const* field)
	{
		lua_getfield(L, index, field);
		int value = lua_isnumber(L, -1) ? static_cast<int>(lua_tointeger(L, -1)) : 0;
		lua_pop(L, 1);
		return value;
	}

	PendingEditBoxRequest take_pending_edit_box_request(lua_State *L)
	{
		PendingEditBoxRequest request;
		lua_getfield(L, LUA_REGISTRYINDEX, kEditBoxRequestRegistryKey);
		if (lua_istable(L, -1)) {
			request.focus = table_bool_field(L, -1, "focus");
			request.has_cursor = table_bool_field(L, -1, "has_cursor");
			request.character_index = table_int_field(L, -1, "character_index");
			request.after = table_bool_field(L, -1, "after");
			request.has_selection = table_bool_field(L, -1, "has_selection");
			request.selection_start = table_int_field(L, -1, "selection_start");
			request.selection_stop = table_int_field(L, -1, "selection_stop");
			request.requested = request.focus || request.has_cursor || request.has_selection;
		}
		lua_pop(L, 1);
		clear_pending_edit_box_request(L);
		return request;
	}

	void queue_pending_edit_box_focus(lua_State *L)
	{
		ensure_edit_box_request_table(L);
		set_field(L, "focus", true);
		lua_pop(L, 1);
	}

	void queue_pending_edit_box_cursor(lua_State *L, int character_index, bool after)
	{
		ensure_edit_box_request_table(L);
		set_field(L, "focus", true);
		set_field(L, "has_cursor", true);
		set_field(L, "character_index", character_index);
		set_field(L, "after", after);
		lua_pop(L, 1);
	}

	void queue_pending_edit_box_selection(lua_State *L, int start, int stop)
	{
		ensure_edit_box_request_table(L);
		set_field(L, "focus", true);
		set_field(L, "has_selection", true);
		set_field(L, "selection_start", start);
		set_field(L, "selection_stop", stop);
		lua_pop(L, 1);
	}

	void apply_pending_edit_box_request(lua_State *L, AutomationHost *host)
	{
		auto request = take_pending_edit_box_request(L);
		if (!request.requested || !host)
			return;

		if (request.has_selection)
			host->Ui().SetSubtitleEditBoxSelection(request.selection_start, request.selection_stop);
		else if (request.has_cursor)
			host->Ui().SetSubtitleEditBoxCursor(request.character_index, request.after);
		else if (request.focus)
			host->Ui().FocusSubtitleEditBox();
	}

	bool can_queue_edit_box_request(lua_State *L, AutomationHost *host)
	{
		auto runtime_state = LuaGetAutomationRuntimeStateSnapshot(L);
		bool can_focus_edit_box = host && host->Ui().CanFocusSubtitleEditBox();
		return CanQueueSubtitleEditBoxRequest(runtime_state, can_focus_edit_box);
	}

	int get_file_name(lua_State *L)
	{
		if (auto *host = get_host(L)) {
			if (auto filename = host->TryGetFileName()) {
				push_value(L, *filename);
				return 1;
			}
		}
		lua_pushnil(L);
		return 1;
	}

	int get_translation(lua_State *L)
	{
		push_value(L, get_services(L).Translate(check_string(L, 1)));
		return 1;
	}

	int clipboard_get(lua_State *L) {
		auto data = get_services(L).GetClipboard();
		if (data.empty()) {
			lua_pushnil(L);
			return 1;
		}
		auto *buffer = strndup(data);
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushliteral(L, "char *");
		lua_pushlightuserdata(L, buffer);
		lua_call(L, 2, 1);
		return 1;
	}

	int clipboard_set(lua_State *L) {
		push_value(L, get_services(L).SetClipboard(check_string(L, 1)));
		return 1;
	}

	int clipboard_text(lua_State *L) {
		auto data = get_services(L).GetClipboard();
		// The legacy char * API stops at the first embedded NUL.
		if (data.empty()) lua_pushnil(L);
		else lua_pushstring(L, data.c_str());
		return 1;
	}

	int clipboard_native(lua_State *L) {
		lua_createtable(L, 0, 2);
		set_field<clipboard_text>(L, "get");
		set_field<clipboard_set>(L, "set");
		return 1;
	}

	int clipboard_init(lua_State *L)
	{
		agi::lua::do_register_lib_table(L, {});
		lua_createtable(L, 0, 2);
		lua_pushvalue(L, -2);
		lua_pushcclosure(L, exception_wrapper<clipboard_get>, 1);
		lua_setfield(L, -2, "get");
		set_field<clipboard_set>(L, "set");
		lua_remove(L, -2);
		return 1;
	}

	int frame_from_ms(lua_State *L)
	{
		int ms = lua_tointeger(L, -1);
		lua_pop(L, 1);
		if (auto *host = get_host(L)) {
			if (auto frame = host->Media().FrameFromMs(ms)) {
				push_value(L, *frame);
				return 1;
			}
		}
		lua_pushnil(L);

		return 1;
	}

	int ms_from_frame(lua_State *L)
	{
		int frame = lua_tointeger(L, -1);
		lua_pop(L, 1);
		if (auto *host = get_host(L)) {
			if (auto ms = host->Media().MsFromFrame(frame)) {
				push_value(L, *ms);
				return 1;
			}
		}
		lua_pushnil(L);
		return 1;
	}

	int video_size(lua_State *L)
	{
		if (auto *host = get_host(L)) {
			if (auto video = host->Media().TryGetVideoInfo()) {
				push_value(L, video->width);
				push_value(L, video->height);
				push_value(L, video->aspect_ratio);
				push_value(L, video->aspect_ratio_type);
				return 4;
			}
		}
		lua_pushnil(L);
		return 1;
	}

	int get_keyframes(lua_State *L)
	{
		if (auto *host = get_host(L)) {
			push_value(L, host->Media().GetKeyframes());
		}
		else
			lua_pushnil(L);
		return 1;
	}

	int decode_path(lua_State *L)
	{
		std::string path = check_string(L, 1);
		lua_pop(L, 1);
		if (auto *host = get_host(L))
			push_value(L, host->DecodePath(path));
		else
			push_value(L, config::path->Decode(path));
		return 1;
	}

	int cancel_script(lua_State *L)
	{
		lua_pushnil(L);
		throw error_tag();
	}

	int observed_stack_trace(lua_State *L) {
		auto *cancelled = static_cast<bool *>(lua_touserdata(L, lua_upvalueindex(1)));
		if (LuaIsWorkspaceCancellation(L, 1)) {
			*cancelled = true;
			lua_pushnil(L);
			return 1;
		}
		if (lua_isnil(L, 1)) {
			lua_Debug frame;
			for (int level = 1; lua_getstack(L, level, &frame); ++level) {
				lua_getinfo(L, "f", &frame);
				bool matches = lua_tocfunction(L, -1) == exception_wrapper<cancel_script>;
				lua_pop(L, 1);
				if (matches) {
					*cancelled = true;
					break;
				}
			}
		}
		return add_stack_trace(L);
	}

	int lua_register_workspace_source(lua_State *L) {
		auto request = LuaGetWorkspaceRunRequest(L);
		if (!request)
			return 0;
		auto identity = check_string(L, 1);
		auto text = check_string(L, 2);
		auto source = request->sources->Register({.uri = MakeLuaWorkspaceSourceUri(request->invocation_id, identity, 0),
												  .source_identity = identity,
												  .display_name = "Template expression",
												  .text = std::move(text)});
		push_value(L, "=" + source->uri);
		return 1;
	}

	int lua_is_debug_template_enabled(lua_State *L)
	{
		lua_getfield(L, LUA_REGISTRYINDEX, kTemplateDebugEnabledRegistryKey);
		bool enabled = !!lua_toboolean(L, -1);
		lua_pop(L, 1);
		push_value(L, enabled);
		return 1;
	}

	struct TextExtents {
		double width, height, descent, leading;

		int Push(lua_State *L) const {
			push_value(L, width);
			push_value(L, height);
			push_value(L, descent);
			push_value(L, leading);
			return 4;
		}
	};

	struct TextExtentCache {
		struct StyleMeasurements {
			AssStyle style;
			std::unordered_map<std::string, TextExtents> measurements;
		};

		AutomationTextExtentsContext context;
		std::list<StyleMeasurements> styles;
		size_t count = 0;

		StyleMeasurements& SelectStyle(AssStyle& style) {
			// Compare exact fields before serialization rounds numbers. Scripts can
			// replace a table or mutate it between any two measurements.
			AssCompat::NormalizeStyleField(style.name);
			AssCompat::NormalizeStyleField(style.font);
			auto it = std::ranges::find(styles, style, &StyleMeasurements::style);
			if (it != styles.end()) {
				styles.splice(styles.begin(), styles, it);
			}
			else {
				style.UpdateData();
				if (styles.size() == 8 || count == 256) {
					count -= styles.back().measurements.size();
					styles.pop_back();
				}
				styles.push_front({.style = style, .measurements = {}});
			}
			return styles.front();
		}
	};

	int lua_get_audio_selection(lua_State *L)
	{
		if (auto *host = get_host(L)) {
			if (auto audio_selection = host->Media().TryGetAudioSelection()) {
				push_value(L, audio_selection->begin);
				push_value(L, audio_selection->end);
				return 2;
			}
		}
		lua_pushnil(L);
		return 1;
	}

	int lua_get_visual_guides(lua_State *L)
	{
		AutomationVisualGuideSnapshot snapshot;
		if (auto *host = get_host(L)) {
			if (auto guides = host->Ui().TryGetVisualGuides())
				snapshot = std::move(*guides);
		}

		LuaPushVisualGuideSnapshot(L, snapshot);
		return 1;
	}

	int lua_scroll_audio_to(lua_State *L)
	{
		int time_ms = check_int(L, 1);
		auto *host = get_host(L);
		push_value(L, host && host->Ui().ScrollAudioToTime(time_ms));
		return 1;
	}

	int lua_set_status_text(lua_State *L)
	{
		auto *host = get_host(L);
		if (!host) {
			lua_pushnil(L);
			return 1;
		}
		std::string text = check_string(L, 1);
		lua_pop(L, 1);
		host->Ui().ShowStatus(text);
		return 0;
	}

	int lua_focus_edit_box(lua_State *L)
	{
		auto *host = get_host(L);
		bool available = can_queue_edit_box_request(L, host);
		if (available)
			queue_pending_edit_box_focus(L);
		push_value(L, available);
		return 1;
	}

	int lua_get_edit_box_cursor(lua_State *L)
	{
		if (auto *host = get_host(L)) {
			if (auto cursor = host->Ui().TryGetSubtitleEditBoxCursor()) {
				push_value(L, cursor->start);
				push_value(L, cursor->stop);
				return 2;
			}
		}

		lua_pushnil(L);
		return 1;
	}

	int lua_set_edit_box_cursor(lua_State *L)
	{
		auto *host = get_host(L);
		bool available = can_queue_edit_box_request(L, host);

		if (available) {
			int top = lua_gettop(L);
			if (top >= 2 && lua_isboolean(L, 2)) {
				// (character_index, after) — legacy cursor mode
				int character_index = check_int(L, 1);
				bool after = !!lua_toboolean(L, 2);
				queue_pending_edit_box_cursor(L, character_index, after);
			}
			else if (top >= 2) {
				// (start, stop) — selection mode
				int start = check_int(L, 1);
				int stop = check_int(L, 2);
				queue_pending_edit_box_selection(L, start, stop);
			}
			else {
				// (character_index) — cursor at offset, after=false
				int character_index = check_int(L, 1);
				queue_pending_edit_box_cursor(L, character_index, false);
			}
		}

		push_value(L, available);
		return 1;
	}

	int project_properties(lua_State *L)
	{
		auto *host = get_host(L);
		if (!host)
			lua_pushnil(L);
		else if (auto project = host->TryGetProjectProperties()) {
			lua_createtable(L, 0, 14);
#define PUSH_FIELD(name) set_field(L, #name, project->name)
			PUSH_FIELD(automation_scripts);
			PUSH_FIELD(export_filters);
			PUSH_FIELD(export_encoding);
			PUSH_FIELD(style_storage);
			PUSH_FIELD(video_zoom);
			PUSH_FIELD(ar_value);
			PUSH_FIELD(scroll_position);
			PUSH_FIELD(active_row);
			PUSH_FIELD(ar_mode);
			PUSH_FIELD(video_position);
#undef PUSH_FIELD
			set_field(L, "audio_file", project->audio_file);
			set_field(L, "video_file", project->video_file);
			set_field(L, "timecodes_file", project->timecodes_file);
			set_field(L, "keyframes_file", project->keyframes_file);
		}
		else
			lua_pushnil(L);
		return 1;
	}

	class LuaFeature {
		int myid = 0;
	protected:
		lua_State *L;

		void RegisterFeature();
		void UnregisterFeature();

		void GetFeatureFunction(const char *function) const;

		LuaFeature(lua_State *L) : L(L) { }
	};

	/// Run a lua function on a background thread
	/// @param L Lua state
	/// @param nargs Number of arguments the function takes
	/// @param nresults Number of values the function returns
	/// @param bsr Background script runner to use for the progress dialog
	/// @param invocation Structured invocation metadata for the current feature call.
	/// @throws agi::UserCancelException if the function fails to run to completion (either due to cancelling or errors)
	void LuaThreadedCall(lua_State *L, int nargs, int nresults, AutomationRunner& bsr, AutomationInvocation const& invocation, AutomationInvocationOutcome *outcome = nullptr);

	class LuaScript;
	class LuaCommand final : public AutomationMacro, private LuaFeature {
		std::string cmd_name;
		std::string execution_id;
		std::string display;
		std::string help;
		int cmd_type;
		LuaScript *owner;

		public:
		LuaCommand(lua_State *L);
		~LuaCommand() override;

		[[nodiscard]] std::string const& Name() const override { return cmd_name; }
		[[nodiscard]] std::string const& Display() const override { return display; }
		[[nodiscard]] std::string const& Help() const override { return help; }
		[[nodiscard]] std::string_view ExecutionId() const override { return execution_id; }
		int Type() const override { return cmd_type; }
		AutomationInvocationOutcome Run(AutomationMacroContext const& context) override;
		bool Validate(AutomationMacroContext const& context) override;
		bool ValidateForWorkspace(AutomationMacroContext const& context,
								  std::shared_ptr<LuaWorkspaceRunRequest const> const& request,
								  AutomationRunner& runner) override;
		bool IsActive(AutomationMacroContext const& context) override;

		static int LuaRegister(lua_State *L);
	};

	class LuaExportFilter final : public AutomationExportFilter, private LuaFeature {
		std::string name;
		std::string description;
		int priority;
		bool has_config;
		bool config_failed = false;
		std::shared_ptr<LuaDialog> config_dialog;

		public:
		LuaExportFilter(lua_State *L);
		static int LuaRegister(lua_State *L);
		[[nodiscard]] std::string const& Name() const override { return name; }
		void SetName(std::string value) override { name = std::move(value); }
		[[nodiscard]] std::string const& Description() const override { return description; }
		[[nodiscard]] int Priority() const override { return priority; }
		std::shared_ptr<AutomationDialog> GenerateConfigDialog(AutomationMacroContext const& context) override;
		void ReleaseConfigDialog() noexcept override {
			config_dialog.reset();
			config_failed = false;
		}
		void ValidateConfig() const override;
		void ProcessSubs(AssFile *subs, std::shared_ptr<AutomationHost> host, AutomationUiAnchor anchor) override;
	};
	class LuaScript final : public AutomationScriptInstance {
		agi::fs::path filename;
		agi::fs::path builtin_root;
		std::vector<agi::fs::path> include_path;
		std::shared_ptr<AutomationRuntimeServices> services;
		std::shared_ptr<AutomationFeatureRegistry> feature_registry;
		lua_State *L = nullptr;
		std::shared_ptr<AutomationHost> automation_host;
		AutomationRuntimeTraceSink *runtime_trace_sink = nullptr;
		AutomationDebugSession *debug_session = nullptr;
		std::unique_ptr<AutomationLuaDebugBackend> debug_backend;
		std::map<std::string, LuaWorkspaceSource, std::less<>> compiled_sources;
		std::set<std::string, std::less<>> ambiguous_sources;
		bool macro_running = false;
		TextExtentCache *text_extent_cache = nullptr;
		AutomationRuntimeStateSnapshot *invocation_snapshot = nullptr;
		static int LuaSetDebugTemplateContext(lua_State *L) {
			LuaSetAutomationTemplateDebugContext(L, lua_gettop(L) >= 1 ? 1 : 0, GetScriptObject(L)->invocation_snapshot);
			return 0;
		}
		static int LuaTextExtents(lua_State *L);
		int jit_status_ref = LUA_NOREF;
		void RecordCompiledSource(agi::fs::path const& filename, std::string_view text);

		std::string name;
		std::string description;
		std::string author;
		std::string version;

		std::vector<AutomationMacro *> macros;
		std::vector<std::unique_ptr<LuaCommand>> owned_macros;
		std::vector<LuaCommand *> pending_macros;
		std::vector<std::unique_ptr<LuaExportFilter>> filters;
		std::vector<LuaExportFilter*> pending_filters;
		std::vector<AutomationMacro *> active_macros;
		std::vector<AutomationExportFilter *> active_filters;

		/// load script and create internal structures etc.
		void Create();
		/// destroy internal structures, unreg features and delete environment
		void Destroy();

		static int LuaInclude(lua_State *L);

	public:
	LuaScript(agi::fs::path const& filename, std::shared_ptr<AutomationRuntimeServices> services);
	~LuaScript() override { Destroy(); }

	void RegisterCommand(LuaCommand *command);
	void UnregisterCommand(LuaCommand *command);
	void QueueCommand(std::unique_ptr<LuaCommand> command);
	void QueueFilter(std::unique_ptr<LuaExportFilter> filter);

	static LuaScript *GetScriptObject(lua_State *L);
	int CallWithInvocationCache(lua_State *state, int nargs, int nresults, int error_handler) {
		TextExtentCache cache;
		// Template updates change only the debug context. Keep the captured selection,
		// project and keyframes on this call's stack for synchronous trace delivery.
		auto snapshot = runtime_trace_sink != nullptr ? LuaGetAutomationRuntimeStateSnapshot(state) : std::nullopt;
		auto *previous_cache = std::exchange(text_extent_cache, &cache);
		auto *previous_snapshot = std::exchange(invocation_snapshot, snapshot ? &*snapshot : nullptr);
		auto restore = agi::make_scope_exit([&] {
			invocation_snapshot = previous_snapshot;
			text_extent_cache = previous_cache;
		});
		// A feature registered from a coroutine has its own argument stack.
		return lua_pcall(state, nargs, nresults, error_handler);
	}
	[[nodiscard]] std::shared_ptr<AutomationHost> GetAutomationHost() const { return automation_host; }
	[[nodiscard]] AutomationRuntimeTraceSink *GetRuntimeTraceSink() const { return runtime_trace_sink; }
	[[nodiscard]] AutomationLuaDebugBackend *GetDebugBackend() const { return debug_backend.get(); }
	[[nodiscard]] AutomationDebugSession *GetDebugSession() const { return debug_session; }
	void PrepareWorkspaceSources(LuaWorkspaceRunRequest const& request);
	[[nodiscard]] bool IsMacroRunning() const { return macro_running; }
	void SetMacroRunning(bool value) { macro_running = value; }
	[[nodiscard]] bool IsJitEnabled() const;

	[[nodiscard]] agi::fs::path GetFilename() const override { return filename; }
	[[nodiscard]] agi::fs::path GetPrettyFilename() const { return filename.filename(); }
	void Reload() override { Create(); }

	[[nodiscard]] std::string GetName() const override { return name; }
	[[nodiscard]] std::string GetDescription() const override { return description; }
	[[nodiscard]] std::string GetAuthor() const override { return author; }
	[[nodiscard]] std::string GetVersion() const override { return version; }
	[[nodiscard]] bool GetLoadedState() const override { return L != nullptr; }

	[[nodiscard]] std::vector<AutomationMacro *> GetRuntimeMacros() const override { return macros; }
	[[nodiscard]] std::vector<AutomationExportFilter *> GetRuntimeFilters() const override;
	void SetFeatureRegistry(std::shared_ptr<AutomationFeatureRegistry> registry) override;
	void CommitPendingFeatures() override;
	[[nodiscard]] std::string GetEngineName() const override { return "Lua"; }
	[[nodiscard]] std::optional<AutomationRuntimeStateSnapshot> TryGetRuntimeStateSnapshot() const override;
	void SetRuntimeTraceSink(AutomationRuntimeTraceSink *sink) override;
	void SetAutomationHost(std::shared_ptr<AutomationHost> host) override;
	void SetDebugSession(AutomationDebugSession *session) override;

	private:
		void UpdateTemplateDebugEnabledFlag();
	};

	int LuaScript::LuaTextExtents(lua_State *L)
	{
		argcheck(L, !!lua_istable(L, 1), 1, "");
		argcheck(L, lua_isstring(L, 2) != 0, 2, "");

		// Validate the style even on hits, including fields not used by the platform.
		lua_getfield(L, 1, "class");
		if (lua_isstring(L, -1) == 0) {
			return error(L, "Not a style entry");
		}
		std::string actual_class{lua_tostring(L, -1)};
		lua_pop(L, 1);
		agi::util::strings::to_lower_inplace(actual_class);
		if (actual_class != "style") {
			return error(L, "Not a style entry");
		}
		auto *cache = GetScriptObject(L)->text_extent_cache;
		// Keep a private copy while reading fields. __index may re-enter Lua.
		auto style = cache != nullptr && !cache->styles.empty() ? cache->styles.front().style : AssStyle{};
		lua_pushvalue(L, 1);
		LuaAssFile::ReadStyleFields(L, style);
		lua_pop(L, 1);
		auto text = check_string(L, 2);
		std::optional<TextExtentCache> local;
		if (cache == nullptr) {
			cache = &local.emplace();
		}
		auto& selected = cache->SelectStyle(style);
		if (auto it = selected.measurements.find(text); it != selected.measurements.end()) {
			return it->second.Push(L);
		}

		TextExtents result;
		if (!get_services(L).CalculateTextExtents(cache->context, selected.style, text, result.width, result.height, result.descent, result.leading)) {
			return error(L, "Some internal error occurred calculating text_extents");
		}
		if (text.size() <= 4096 && cache->count < 256) {
			selected.measurements.emplace(std::move(text), result);
			++cache->count;
		}
		return result.Push(L);
	}

	class ScopedInvocationObservation final : public AutomationRuntimeTraceSink {
		LuaScript *script;
		AutomationRuntimeTraceSink *previous;
		std::shared_ptr<AutomationInvocationObserver> observer;
		AutomationInvocationOutcome outcome = AutomationInvocationOutcome::Failed;
		bool template_failed = false;
		bool observer_failed = false;

		public:
		ScopedInvocationObservation(LuaScript *script, std::shared_ptr<AutomationInvocationObserver> observer)
			: script(script), previous(script->GetRuntimeTraceSink()), observer(std::move(observer)) {
			if (this->observer)
				script->SetRuntimeTraceSink(this);
		}

		~ScopedInvocationObservation() override {
			if (!observer)
				return;
			script->SetRuntimeTraceSink(previous);
			if (outcome == AutomationInvocationOutcome::Cancelled && template_failed)
				outcome = AutomationInvocationOutcome::Failed;
			try {
				observer->OnInvocationFinished(outcome);
			}
			catch (...) {
				LOG_E("automation/observer") << "Invocation observer failed while publishing its final state";
			}
		}

		void SetOutcome(AutomationInvocationOutcome value) { outcome = value; }

		void OnRuntimeStateSnapshot(AutomationRuntimeStateSnapshot const& snapshot) override {
			if (previous)
				previous->OnRuntimeStateSnapshot(snapshot);
			if (snapshot.invocation.kind != AutomationInvocationKind::MacroRun)
				return;
			if (snapshot.template_debug) {
				auto const& state = *snapshot.template_debug;
				template_failed = state.parse_error.has_value() || state.runtime_error.has_value() || state.kind == "code-parse" || state.kind == "code-error" || state.kind == "expression-parse" || state.kind == "expression-error";
			}
			if (observer_failed)
				return;
			try {
				observer->OnRuntimeStateSnapshot(snapshot);
			}
			catch (...) {
				observer_failed = true;
				LOG_E("automation/observer") << "Invocation observer failed while receiving a runtime snapshot";
			}
		}
	};

	LuaScript::LuaScript(agi::fs::path const& filename, std::shared_ptr<AutomationRuntimeServices> services)
		: filename(filename), services(std::move(services)) {
		if (!this->services)
			throw AutomationError("Lua runtime services are unavailable");
		builtin_root = config::path->Decode("?data/automation/include");
		auto is_standard = [&](agi::fs::path const& path) {
			return (std::filesystem::absolute(path) / ".").lexically_normal() == (builtin_root / ".").lexically_normal();
		};
		include_path.emplace_back(filename.parent_path());

		for (auto probe = filename.parent_path(); !probe.empty();) {
			auto candidate = probe / "include";
			if (is_standard(candidate) || agi::fs::DirectoryExists(candidate)) {
				include_path.emplace_back(std::move(candidate));
				break;
			}
			auto parent = probe.parent_path();
			if (parent == probe)
				break;
			probe = std::move(parent);
		}

		std::string include_paths = OPT_GET("Path/Automation/Include")->GetString();
		for (auto tok : agi::Split(include_paths, '|')) {
			auto path = config::path->Decode(agi::str(tok));
			if (path.is_absolute() && (is_standard(path) || agi::fs::DirectoryExists(path)))
				include_path.emplace_back(std::move(path));
		}
		Create();
	}

	void LuaScript::Create()
	{
		Destroy();

		name = agi::fs::PathToString(GetPrettyFilename());

		// create lua environment
		L = luaL_newstate();
		if (!L) {
			description = "Could not initialize Lua state";
			return;
		}
		debug_backend = agi::make_unique<AutomationLuaDebugBackend>(L, GetFilename());
		SetScriptSourceObserver(L, [this](agi::fs::path const& filename, std::string_view text) { RecordCompiledSource(filename, text); });
		if (debug_session)
			debug_backend->SetSession(debug_session);

		bool loaded = false;
		auto cleanup_on_failure = agi::make_scope_exit([&] {
			if (!loaded)
				Destroy();
		});
		LuaStackcheck stackcheck(L);

		// register standard libs
		preload_modules(L);
		PreloadAss(L);
		lua_getglobal(L, "package");
		lua_getfield(L, -1, "preload");
		set_field<clipboard_native>(L, "aegisub.__clipboard_native");
		lua_pop(L, 2);
		debug_backend->InstallSetHookGuard();
		lua_getglobal(L, "jit");
		lua_getfield(L, -1, "status");
		jit_status_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_pop(L, 1);
		stackcheck.check_stack(0);

		// dofile and loadfile are replaced with include
		lua_pushnil(L);
		lua_setglobal(L, "dofile");
		lua_pushnil(L);
		lua_setglobal(L, "loadfile");
		push_value(L, exception_wrapper<LuaInclude>);
		lua_setglobal(L, "include");

		// Replace the default lua module loader with our unicode compatible
		// one and set the module search path
		if (!Install(L, include_path, builtin_root)) {
			description = get_string_or_default(L, 1);
			lua_pop(L, 1);
			return;
		}
		stackcheck.check_stack(0);

		// prepare stuff in the registry

		// store the script's filename
		push_value(L, GetFilename().stem());
		lua_setfield(L, LUA_REGISTRYINDEX, "filename");
		stackcheck.check_stack(0);

		push_value(L, services.get());
		lua_setfield(L, LUA_REGISTRYINDEX, "automation_runtime_services");

		// reference to the script object
		push_value(L, this);
		lua_setfield(L, LUA_REGISTRYINDEX, "aegisub");
		stackcheck.check_stack(0);

		if (automation_host)
			LuaSetAutomationHost(L, automation_host);
		if (runtime_trace_sink)
			LuaSetAutomationRuntimeTraceSink(L, runtime_trace_sink);
		UpdateTemplateDebugEnabledFlag();

		// make "aegisub" table
		lua_pushstring(L, "aegisub");
		lua_createtable(L, 0, 23);

		set_field<LuaCommand::LuaRegister>(L, "register_macro");
		set_field<LuaExportFilter::LuaRegister>(L, "register_filter");
		set_field<LuaTextExtents>(L, "text_extents");
		set_field<frame_from_ms>(L, "frame_from_ms");
		set_field<ms_from_frame>(L, "ms_from_frame");
		set_field<video_size>(L, "video_size");
		set_field<get_keyframes>(L, "keyframes");
		set_field<decode_path>(L, "decode_path");
		set_field<cancel_script>(L, "cancel");
		set_field<LuaSetDebugTemplateContext>(L, "__set_debug_template_context");
		set_field<lua_is_debug_template_enabled>(L, "__is_debug_template_enabled");
		set_field<lua_register_workspace_source>(L, "__register_workspace_source");
		set_field(L, "lua_automation_version", 4);
		set_field<clipboard_init>(L, "__init_clipboard");
		set_field<get_file_name>(L, "file_name");
		set_field<get_translation>(L, "gettext");
		set_field<project_properties>(L, "project_properties");
		set_field<lua_get_audio_selection>(L, "get_audio_selection");
		set_field<lua_scroll_audio_to>(L, "scroll_audio_to");
		set_field<lua_get_visual_guides>(L, "get_visual_guides");
		set_field<lua_set_status_text>(L, "set_status_text");
		set_field<lua_focus_edit_box>(L, "focus_edit_box");
		set_field<lua_get_edit_box_cursor>(L, "get_edit_box_cursor");
		set_field<lua_set_edit_box_cursor>(L, "set_edit_box_cursor");

		// store aegisub table to globals
		lua_settable(L, LUA_GLOBALSINDEX);
		stackcheck.check_stack(0);
		services->InstallLuaModules(L);
		stackcheck.check_stack(0);
		debug_backend->CaptureRuntimeBaseline();

		auto workspace_request = workspace_load_request;
		std::optional<bool> original_jit_enabled;
		int jit_table_ref = LUA_NOREF;
		int jit_on_ref = LUA_NOREF;
		int jit_off_ref = LUA_NOREF;
		int jit_on_wrapper_ref = LUA_NOREF;
		int jit_off_wrapper_ref = LUA_NOREF;
		auto restore_workspace_load = agi::make_scope_exit([&] {
			if (!workspace_request)
				return;
			debug_backend->SetWorkspaceRunRequest({});
			LuaSetWorkspaceRunRequest(L, {});
			if (!original_jit_enabled)
				return;

			std::optional<bool> desired_jit_enabled;
			if (loaded) {
				lua_getfield(L, LUA_REGISTRYINDEX, kWorkspaceJitDesiredModeRegistryKey);
				if (lua_isboolean(L, -1))
					desired_jit_enabled = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
			lua_pushnil(L);
			lua_setfield(L, LUA_REGISTRYINDEX, kWorkspaceJitPreparingRegistryKey);
			lua_pushnil(L);
			lua_setfield(L, LUA_REGISTRYINDEX, kWorkspaceJitDesiredModeRegistryKey);

			lua_rawgeti(L, LUA_REGISTRYINDEX, jit_table_ref);
			auto restore_jit_function = [&](char const *name, int original_ref, int wrapper_ref) {
				lua_getfield(L, -1, name);
				lua_rawgeti(L, LUA_REGISTRYINDEX, wrapper_ref);
				bool unchanged = lua_rawequal(L, -1, -2) != 0;
				lua_pop(L, 2);
				if (unchanged) {
					lua_rawgeti(L, LUA_REGISTRYINDEX, original_ref);
					lua_setfield(L, -2, name);
				}
			};
			restore_jit_function("on", jit_on_ref, jit_on_wrapper_ref);
			restore_jit_function("off", jit_off_ref, jit_off_wrapper_ref);
			lua_pop(L, 1);
			luaL_unref(L, LUA_REGISTRYINDEX, jit_table_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, jit_on_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, jit_off_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, jit_on_wrapper_ref);
			luaL_unref(L, LUA_REGISTRYINDEX, jit_off_wrapper_ref);

			auto restore_mode = desired_jit_enabled.value_or(*original_jit_enabled);
			if (luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | (restore_mode ? LUAJIT_MODE_ON : LUAJIT_MODE_OFF)) != 1)
				LOG_E("automation/workspace") << "Could not restore the requested LuaJIT engine state after loading a Workspace script";
		});
		if (workspace_request) {
			if (!workspace_request->sources || !workspace_request->stop_requested)
				throw AutomationError("Invalid Lua Workspace script load request");
			LuaSetWorkspaceRunRequest(L, workspace_request);
			debug_backend->SetWorkspaceRunRequest(workspace_request);
			original_jit_enabled = IsJitEnabled();

			lua_getglobal(L, "jit");
			lua_pushvalue(L, -1);
			jit_table_ref = luaL_ref(L, LUA_REGISTRYINDEX);
			auto replace_jit_function = [&](char const *name, bool enabled, int& original_ref, int& wrapper_ref) {
				lua_getfield(L, -1, name);
				original_ref = luaL_ref(L, LUA_REGISTRYINDEX);
				lua_rawgeti(L, LUA_REGISTRYINDEX, original_ref);
				push_value(L, enabled);
				lua_pushcclosure(L, lua_workspace_jit_mode, 2);
				lua_pushvalue(L, -1);
				wrapper_ref = luaL_ref(L, LUA_REGISTRYINDEX);
				lua_setfield(L, -2, name);
			};
			replace_jit_function("on", true, jit_on_ref, jit_on_wrapper_ref);
			replace_jit_function("off", false, jit_off_ref, jit_off_wrapper_ref);
			lua_pop(L, 1);
			push_value(L, true);
			lua_setfield(L, LUA_REGISTRYINDEX, kWorkspaceJitPreparingRegistryKey);
			lua_pushnil(L);
			lua_setfield(L, LUA_REGISTRYINDEX, kWorkspaceJitDesiredModeRegistryKey);

			if (luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_FLUSH) != 1 ||
				luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF) != 1)
				throw AutomationError("Could not disable LuaJIT while loading a Workspace script");
		}

		// load user script
		if (!LoadMainFile(L, GetFilename())) {
			description = get_string_or_default(L, 1);
			lua_pop(L, 1);
			return;
		}
		stackcheck.check_stack(1);

		// Insert our error handler under the user's script
		lua_pushcclosure(L, add_stack_trace, 0);
		lua_insert(L, -2);

		// and execute it
		// this is where features are registered
		if (lua_pcall(L, 0, 0, -2)) {
			// error occurred, assumed to be on top of Lua stack
			description = agi::format("Error initialising Lua script \"%s\":\n\n%s", agi::fs::PathToString(GetPrettyFilename()), get_string_or_default(L, -1));
			lua_pop(L, 2); // error + error handler
			return;
		}
		lua_pop(L, 1); // error handler
		stackcheck.check_stack(0);

		lua_getglobal(L, "version");
		if (lua_isnumber(L, -1) && lua_tointeger(L, -1) == 3) {
			lua_pop(L, 1); // just to avoid tripping the stackcheck in debug
			description = "Attempted to load an Automation 3 script as an Automation 4 Lua script. Automation 3 is no longer supported.";
			return;
		}

		name = get_global_string(L, "script_name");
		description = get_global_string(L, "script_description");
		author = get_global_string(L, "script_author");
		version = get_global_string(L, "script_version");

		if (name.empty())
			name = agi::fs::PathToString(GetPrettyFilename());

		lua_pop(L, 1);
		// if we got this far, the script should be ready
		loaded = true;
	}

	void LuaScript::Destroy()
	{
		// Assume the script object is clean if there's no Lua state
		if (!L) return;
		debug_backend.reset();

		pending_macros.clear();
		pending_filters.clear();

		if (feature_registry) {
			for (auto *macro : active_macros)
				feature_registry->DeactivateMacro(*macro);
			for (auto *filter : active_filters)
				feature_registry->DeactivateFilter(*filter);
		}
		active_macros.clear();
		active_filters.clear();
		owned_macros.clear();
		filters.clear();

		lua_close(L);
		L = nullptr;
		jit_status_ref = LUA_NOREF;
		compiled_sources.clear();
		ambiguous_sources.clear();
	}

	bool LuaScript::IsJitEnabled() const {
		lua_rawgeti(L, LUA_REGISTRYINDEX, jit_status_ref);
		if (lua_pcall(L, 0, 1, 0) != 0) {
			auto message = get_string_or_default(L, -1);
			lua_pop(L, 1);
			throw AutomationError("Could not read LuaJIT status: " + message);
		}
		bool valid = lua_isboolean(L, -1);
		bool enabled = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid)
			throw AutomationError("LuaJIT status did not return a boolean");
		return enabled;
	}

	void LuaScript::RecordCompiledSource(agi::fs::path const& filename, std::string_view text) {
		auto uri = NormalizeAutomationDebugSource(agi::fs::PathToString(filename));
		auto [found, inserted] = compiled_sources.try_emplace(uri, LuaWorkspaceSource{
																	   .uri = uri,
																	   .source_identity = uri,
																	   .display_name = agi::fs::PathToString(filename.filename()),
																	   .text = std::string(text)});
		if (!inserted && found->second.text != text)
			ambiguous_sources.insert(uri);
		if (auto request = LuaGetWorkspaceRunRequest(L)) {
			if (ambiguous_sources.contains(uri))
				throw AutomationError("Workspace cannot identify different compiled revisions of the same Lua file; reload the script before running");
			if (!text.empty() && static_cast<unsigned char>(text.front()) == 0x1b)
				throw AutomationError("Workspace cannot display source for a binary Lua chunk");
			if (!request->sources->Find(uri)) {
				auto source = found->second;
				if (request->file_source) {
					auto selected_uri = NormalizeAutomationDebugSource(agi::fs::PathToString(agi::fs::Canonicalize(agi::fs::PathFromString(request->file_source->uri))));
					if (selected_uri == uri && request->file_source->text == text) {
						source = *request->file_source;
						source.uri = uri;
					}
				}
				request->sources->Register(std::move(source));
			}
		}
	}

	void LuaScript::PrepareWorkspaceSources(LuaWorkspaceRunRequest const& request) {
		if (!ambiguous_sources.empty())
			throw AutomationError("Workspace cannot identify different compiled revisions of the same Lua file; reload the script before running");
		if (request.file_source && request.source_override)
			throw AutomationError("Workspace run cannot override a template and select a Lua file at the same time");
		std::string selected_uri;
		if (request.file_source) {
			selected_uri = NormalizeAutomationDebugSource(agi::fs::PathToString(agi::fs::Canonicalize(agi::fs::PathFromString(request.file_source->uri))));
			auto selected = compiled_sources.find(selected_uri);
			if (selected == compiled_sources.end() || selected->second.text != request.file_source->text)
				throw AutomationError("The selected Lua source differs from the compiled script; save and reload it before running");
		}
		for (auto const& [uri, recorded] : compiled_sources) {
			if (!recorded.text.empty() && static_cast<unsigned char>(recorded.text.front()) == 0x1b)
				throw AutomationError("Workspace cannot display source for a binary Lua chunk");
			auto source = request.file_source && uri == selected_uri ? *request.file_source : recorded;
			source.uri = uri;
			request.sources->Register(std::move(source));
		}
	}

	std::vector<AutomationExportFilter *> LuaScript::GetRuntimeFilters() const {
		std::vector<AutomationExportFilter *> ret;
		ret.reserve(filters.size());
		for (auto& filter : filters) ret.push_back(filter.get());
		return ret;
	}

	std::optional<AutomationRuntimeStateSnapshot> LuaScript::TryGetRuntimeStateSnapshot() const
	{
		if (!L)
			return std::nullopt;
		return LuaGetAutomationRuntimeStateSnapshot(L);
	}

	void LuaScript::UpdateTemplateDebugEnabledFlag()
	{
		if (!L)
			return;
		push_value(L, debug_session || runtime_trace_sink);
		lua_setfield(L, LUA_REGISTRYINDEX, kTemplateDebugEnabledRegistryKey);
	}

	void LuaScript::SetRuntimeTraceSink(AutomationRuntimeTraceSink *sink)
	{
		runtime_trace_sink = sink;
		if (L) {
			LuaSetAutomationRuntimeTraceSink(L, sink);
			UpdateTemplateDebugEnabledFlag();
		}
	}

	void LuaScript::SetAutomationHost(std::shared_ptr<AutomationHost> host)
	{
		automation_host = std::move(host);
		if (L)
			LuaSetAutomationHost(L, automation_host);
	}

	void LuaScript::SetDebugSession(AutomationDebugSession *session)
	{
		debug_session = session;
		UpdateTemplateDebugEnabledFlag();
		if (debug_backend)
			debug_backend->SetSession(session);
	}

	void LuaScript::RegisterCommand(LuaCommand *command)
	{
		for (auto macro : macros) {
			if (macro->Name().c_str() == command->Name().c_str()) {
				error(L, "A macro named '%s' is already defined in script '%s'",
					  command->Display().c_str(), name.c_str());
			}
		}
		macros.push_back(command);
	}

	void LuaScript::UnregisterCommand(LuaCommand *command)
	{
		macros.erase(remove(macros.begin(), macros.end(), command), macros.end());
	}

	void LuaScript::QueueCommand(std::unique_ptr<LuaCommand> command)
	{
		RegisterCommand(command.get());
		pending_macros.push_back(command.get());
		owned_macros.emplace_back(std::move(command));
	}

	void LuaScript::QueueFilter(std::unique_ptr<LuaExportFilter> filter)
	{
		pending_filters.push_back(filter.get());
		filters.emplace_back(std::move(filter));
	}

	void LuaScript::SetFeatureRegistry(std::shared_ptr<AutomationFeatureRegistry> registry) {
		if (feature_registry == registry)
			return;
		if (feature_registry) {
			for (auto *macro : active_macros)
				feature_registry->DeactivateMacro(*macro);
			for (auto *filter : active_filters)
				feature_registry->DeactivateFilter(*filter);
		}
		active_macros.clear();
		active_filters.clear();
		pending_macros.clear();
		pending_filters.clear();
		for (auto const& macro : owned_macros)
			pending_macros.push_back(macro.get());
		for (auto const& filter : filters)
			pending_filters.push_back(filter.get());
		feature_registry = std::move(registry);
	}

	void LuaScript::CommitPendingFeatures() {
		if (!feature_registry)
			return;
		while (!pending_macros.empty()) {
			auto *macro = pending_macros.front();
			if (feature_registry->ActivateMacro(*macro)) {
				active_macros.push_back(macro);
				pending_macros.erase(pending_macros.begin());
				continue;
			}
			services->LogWarning(agi::format(
				"Skipping Automation macro '%s' from script '%s' because command '%s' is already registered.",
				macro->Display(), agi::fs::PathToString(filename), macro->Name()));
			pending_macros.erase(pending_macros.begin());
			owned_macros.erase(std::ranges::find_if(owned_macros,
													[&](auto const& owned) { return owned.get() == macro; }));
		}
		while (!pending_filters.empty()) {
			auto *filter = pending_filters.front();
			feature_registry->ActivateFilter(*filter);
			active_filters.push_back(filter);
			pending_filters.erase(pending_filters.begin());
		}
	}

	LuaScript* LuaScript::GetScriptObject(lua_State *L)
	{
		lua_getfield(L, LUA_REGISTRYINDEX, "aegisub");
		void *ptr = lua_touserdata(L, -1);
		lua_pop(L, 1);
		return (LuaScript*)ptr;
	}

	std::shared_ptr<AutomationHost> EnsureLuaScriptHost(lua_State *L, AutomationMacroContext const& context) {
		auto *script = LuaScript::GetScriptObject(L);
		if (context.host)
			script->SetAutomationHost(context.host);
		return script->GetAutomationHost();
	}

	std::shared_ptr<AutomationDebugSession> PrepareLuaDebugSession(lua_State *L, AutomationInvocation const& invocation)
	{
		auto *script = LuaScript::GetScriptObject(L);
		if (!script)
			return {};

		if (script->GetDebugSession())
			return {};

		if (!config::automation_debug_service || !config::automation_debug_service->IsEnabled())
			return {};
		if (config::automation_debug_service->HasLocalSession() && (invocation.kind == AutomationInvocationKind::MacroValidate || invocation.kind == AutomationInvocationKind::MacroIsActive))
			return {};

		auto session = config::automation_debug_service->PrepareSession({
			script->GetEngineName(),
			script->GetFilename(),
			invocation.feature_name
		});
		script->SetDebugSession(session.get());
		return session;
	}

	void FinalizeLuaDebugSession(lua_State *L, std::shared_ptr<AutomationDebugSession> const& session)
	{
		if (!session)
			return;
		if (auto *script = LuaScript::GetScriptObject(L))
			script->SetDebugSession(nullptr);
		if (config::automation_debug_service)
			config::automation_debug_service->ClearSession(session);
	}


	int LuaScript::LuaInclude(lua_State *L)
	{
		const LuaScript *s = GetScriptObject(L);

		const std::string filename(check_string(L, 1));
		agi::fs::path filepath;
		bool builtin = false;

		// Relative or absolute path
		if (std::any_of(filename.begin(), filename.end(), [](char c) { return c == '/' || c == '\\'; }))
			filepath = s->GetFilename().parent_path()/filename;
		else { // Plain filename
			for (auto const& dir : s->include_path) {
				filepath = dir/filename;
				if (agi::fs::FileExists(filepath)) break;
				builtin = LoadBuiltin(L, filepath);
				if (builtin) break;
			}

			if (!builtin && !agi::fs::FileExists(filepath)) {
				for (auto probe = s->GetFilename().parent_path(); !probe.empty();) {
					auto candidate = probe / "include" / filename;
					if (agi::fs::FileExists(candidate)) {
						filepath = std::move(candidate);
						break;
					}
					builtin = LoadBuiltin(L, candidate);
					if (builtin) break;
					auto parent = probe.parent_path();
					if (parent == probe)
						break;
					probe = std::move(parent);
				}
			}
		}

		if (!builtin && !agi::fs::FileExists(filepath))
			return error(L, "Lua include not found: %s", filename.c_str());

		if (!builtin && !LoadFile(L, filepath))
			return error(L, "Error loading Lua include \"%s\":\n%s", filename.c_str(), check_string(L, -1).c_str());

		int pretop = lua_gettop(L) - 1; // don't count the function value itself
		lua_call(L, 0, LUA_MULTRET);
		return lua_gettop(L) - pretop;
	}

	void LuaThreadedCall(lua_State *L, int nargs, int nresults, AutomationRunner& bsr, AutomationInvocation const& invocation, AutomationInvocationOutcome *outcome) {
		bool failed = false;
		bool failure_recorded = false;
		auto result = AutomationInvocationOutcome::Failed;
		std::exception_ptr worker_exception;
		int stack_base = lua_gettop(L) - nargs - 1;
		auto publish_outcome = agi::make_scope_exit([&] {
			if (outcome)
				*outcome = result;
		});
		try {
			bsr.Run([&](AutomationProgress *ps) {
				try {
					auto *script = LuaScript::GetScriptObject(L);
					auto workspace_request = LuaGetWorkspaceRunRequest(L);
					std::optional<bool> original_jit_enabled;
					auto restore_jit = agi::make_scope_exit([&] {
						if (original_jit_enabled && luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | (*original_jit_enabled ? LUAJIT_MODE_ON : LUAJIT_MODE_OFF)) != 1)
							LOG_E("automation/workspace") << "Could not restore the original LuaJIT engine state";
					});
					if (workspace_request) {
						original_jit_enabled = script->IsJitEnabled();
						if (luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_FLUSH) != 1 ||
							luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF) != 1)
							throw AutomationError("Could not disable LuaJIT for interactive Workspace execution");
					}
					LuaProgressSink lps(L, ps, invocation);
					ScopedAutomationDebugInvocation debug_invocation(
						script->GetDebugBackend(),
						invocation);
					bool cancelled = false;
					if (outcome) {
						lua_pushlightuserdata(L, &cancelled);
						lua_pushcclosure(L, observed_stack_trace, 1);
					}
					else
						lua_pushcclosure(L, add_stack_trace, 0);
					lua_insert(L, -nargs - 2);

					auto *backend = script->GetDebugBackend();
					backend->SetWorkspaceRunRequest(workspace_request);
					auto clear_workspace_hook = agi::make_scope_exit([&] { backend->SetWorkspaceRunRequest({}); });
					int status = script->CallWithInvocationCache(L, nargs, nresults, -nargs - 2);
					backend->SetWorkspaceRunRequest({});
					if (status) {
						failed = true;
						result = status == LUA_ERRRUN && cancelled ? AutomationInvocationOutcome::Cancelled : AutomationInvocationOutcome::Failed;
						failure_recorded = result == AutomationInvocationOutcome::Failed;
						if (!lua_isnil(L, -1)) {
							ps->Log("\n\nLua reported a runtime error:\n");
							ps->Log(get_string_or_default(L, -1));
						}
						else if (outcome && !cancelled)
							ps->Log("\n\nLua reported a runtime error with a nil error value.\n");
						lua_pop(L, 2);
					}
					else {
						result = AutomationInvocationOutcome::Completed;
						lua_remove(L, -nresults - 1);
					}

					if (outcome) {
						auto *sink = LuaScript::GetScriptObject(L)->GetRuntimeTraceSink();
						auto snapshot = LuaGetAutomationRuntimeStateSnapshot(L);
						if (sink && snapshot)
							sink->OnRuntimeStateSnapshot(*snapshot);
					}
					if (!workspace_request) {
						lua_gc(L, LUA_GCCOLLECT, 0);
					}
				}
				catch (agi::UserCancelException const&) {
					if (!outcome)
						throw;
					if (!failure_recorded)
						result = AutomationInvocationOutcome::Cancelled;
					worker_exception = std::current_exception();
					lua_settop(L, stack_base);
				}
				catch (...) {
					if (!outcome)
						throw;
					result = AutomationInvocationOutcome::Failed;
					failure_recorded = true;
					worker_exception = std::current_exception();
					lua_settop(L, stack_base);
				}
			});
		}
		catch (agi::UserCancelException const&) {
			if (!failure_recorded)
				result = AutomationInvocationOutcome::Cancelled;
			if (outcome)
				lua_settop(L, stack_base);
			throw;
		}
		catch (...) {
			result = AutomationInvocationOutcome::Failed;
			if (outcome)
				lua_settop(L, stack_base);
			throw;
		}
		if (worker_exception)
			std::rethrow_exception(worker_exception);
		if (failed)
			throw agi::UserCancelException("Script threw an error");
	}

	// LuaFeature
	void LuaFeature::RegisterFeature()
	{
		myid = luaL_ref(L, LUA_REGISTRYINDEX);
	}

	void LuaFeature::UnregisterFeature()
	{
		luaL_unref(L, LUA_REGISTRYINDEX, myid);
	}

	void LuaFeature::GetFeatureFunction(const char *function) const
	{
		// get this feature's function pointers
		lua_rawgeti(L, LUA_REGISTRYINDEX, myid);
		// get pointer for validation function
		push_value(L, function);
		lua_rawget(L, -2);
		// remove the function table
		lua_remove(L, -2);
		assert(lua_isfunction(L, -1));
	}

	// LuaFeatureMacro
	int LuaCommand::LuaRegister(lua_State *L)
	{
		auto command = agi::make_unique<LuaCommand>(L);
		LuaScript::GetScriptObject(L)->QueueCommand(std::move(command));
		return 0;
	}

	LuaCommand::LuaCommand(lua_State *L)
		: LuaFeature(L), display(check_string(L, 1)), help(get_string(L, 2)), cmd_type(MACRO_NORMAL), owner(LuaScript::GetScriptObject(L)) {
		if (!lua_isnoneornil(L, 6)) {
			if (lua_type(L, 6) != LUA_TSTRING)
				error(L, "The macro execution identifier must be a string");
			execution_id = check_string(L, 6);
		}
		lua_getfield(L, LUA_REGISTRYINDEX, "filename");
		cmd_name = agi::format("automation/lua/%s/%s", check_string(L, -1), check_string(L, 1));

		if (!lua_isfunction(L, 3))
			error(L, "The macro processing function must be a function");

		if (lua_isfunction(L, 4))
			cmd_type |= MACRO_VALIDATE;

		if (lua_isfunction(L, 5))
			cmd_type |= MACRO_TOGGLE;

		// new table for containing the functions for this feature
		lua_createtable(L, 0, 3);

		// store processing function
		push_value(L, "run");
		lua_pushvalue(L, 3);
		lua_rawset(L, -3);

		// store validation function
		push_value(L, "validate");
		lua_pushvalue(L, 4);
		lua_rawset(L, -3);

		// store active function
		push_value(L, "isactive");
		lua_pushvalue(L, 5);
		lua_rawset(L, -3);

		// store the table in the registry
		RegisterFeature();
	}

	LuaCommand::~LuaCommand()
	{
		UnregisterFeature();
		LuaScript::GetScriptObject(L)->UnregisterCommand(this);
	}

	static std::vector<int> selected_rows(AutomationMacroContext const& context) {
		auto const& sel = context.selection->GetSelectedSet();
		int offset = context.ass->Info.size() + context.ass->Styles.size();
		std::vector<int> rows;
		rows.reserve(sel.size());
		for (auto line : sel)
			rows.push_back(line->Row + offset + 1);
		sort(begin(rows), end(rows));
		return rows;
	}

	bool LuaCommand::Validate(AutomationMacroContext const& context) {
		if (context.is_current && !context.is_current())
			return false;
		if (context.workspace_invocation_active || owner->IsMacroRunning())
			return false;
		if (!(cmd_type & MACRO_VALIDATE)) return true;
		auto invocation = MakeMacroValidateInvocation(cmd_name);
		auto rows = selected_rows(context);
		int active_row = 0;
		if (auto active_line = context.selection->GetActiveLine())
			active_row = active_line->Row + context.ass->Info.size() + context.ass->Styles.size() + 1;

		auto host = EnsureLuaScriptHost(L, context);
		auto debug_session = PrepareLuaDebugSession(L, invocation);
		auto clear_debug_session = agi::make_scope_exit([&] {
			FinalizeLuaDebugSession(L, debug_session);
		});
		LuaSetAutomationRuntimeState(L, host, invocation, rows, active_row);

		// Error handler goes under the function to call
		lua_pushcclosure(L, add_stack_trace, 0);

		GetFeatureFunction("validate");
		auto subsobj = LuaAssFile::Create(
			L, context.ass,
			invocation.capabilities.allow_modify,
			invocation.capabilities.allow_undo);

		push_value(L, rows);
		if (active_row)
			push_value(L, active_row);
		else
			lua_pushnil(L);

		int err = lua_pcall(L, 3, 2, -5 /* three args, function, error handler */);
		subsobj->ProcessingComplete();

		if (err) {
			get_services(L).LogWarning("Runtime error in Lua macro validation function:\n" + get_string(L, -1));
			lua_pop(L, 2);
			return false;
		}

		bool result = !!lua_toboolean(L, -2);

		std::string new_help_string(get_string(L, -1));
		if (new_help_string.size()) {
			help = new_help_string;
			cmd_type |= MACRO_DYNAMIC_HELP;
		}

		lua_pop(L, 3); // two return values and error handler

		return result;
	}

	bool LuaCommand::ValidateForWorkspace(
		AutomationMacroContext const& context,
		std::shared_ptr<LuaWorkspaceRunRequest const> const& request,
		AutomationRunner& runner) {
		if (context.is_current && !context.is_current())
			throw agi::UserCancelException("The Automation context is no longer current");
		if (!request || !request->sources || !request->stop_requested)
			throw AutomationError("Invalid Lua Workspace validation request");
		if (owner->IsMacroRunning())
			return false;
		if (request->stop_requested->load())
			throw agi::UserCancelException("Cancelled by Lua Workspace");
		if (!(cmd_type & MACRO_VALIDATE))
			return true;

		owner->SetMacroRunning(true);
		auto clear_running = agi::make_scope_exit([&] { owner->SetMacroRunning(false); });
		owner->PrepareWorkspaceSources(*request);
		auto *previous_debug_session = owner->GetDebugSession();
		LuaSetWorkspaceRunRequest(L, request);
		owner->SetDebugSession(nullptr);
		auto clear_workspace_request = agi::make_scope_exit([&] {
			owner->GetDebugBackend()->SetWorkspaceRunRequest({});
			LuaSetWorkspaceRunRequest(L, {});
			owner->SetDebugSession(previous_debug_session);
		});

		LuaStackcheck stackcheck(L);
		auto invocation = MakeMacroValidateInvocation(cmd_name);
		auto rows = selected_rows(context);
		int active_row = 0;
		if (auto active_line = context.selection->GetActiveLine())
			active_row = active_line->Row + context.ass->Info.size() + context.ass->Styles.size() + 1;
		auto host = EnsureLuaScriptHost(L, context);
		LuaSetAutomationRuntimeState(L, host, invocation, rows, active_row);

		GetFeatureFunction("validate");
		auto subsobj = LuaAssFile::Create(
			L, context.ass,
			invocation.capabilities.allow_modify,
			invocation.capabilities.allow_undo);
		push_value(L, rows);
		if (active_row)
			push_value(L, active_row);
		else
			lua_pushnil(L);

		AutomationInvocationOutcome outcome = AutomationInvocationOutcome::Failed;
		try {
			LuaThreadedCall(L, 3, 2, runner, invocation, &outcome);
			if (request->stop_requested->load()) {
				lua_pop(L, 2);
				throw agi::UserCancelException("Cancelled by Lua Workspace");
			}
			subsobj->ProcessingComplete();
		}
		catch (agi::UserCancelException const&) {
			subsobj->Cancel();
			if (outcome == AutomationInvocationOutcome::Failed && !request->stop_requested->load())
				throw AutomationError("Lua macro validation failed");
			throw;
		}
		catch (...) {
			subsobj->Cancel();
			throw;
		}

		bool result = lua_toboolean(L, -2) != 0;
		std::string new_help_string(get_string(L, -1));
		if (!new_help_string.empty()) {
			help = new_help_string;
			cmd_type |= MACRO_DYNAMIC_HELP;
		}
		lua_pop(L, 2);
		stackcheck.check_stack(0);
		return result;
	}

	struct MacroSelection {
		std::set<AssDialogue *> selected;
		AssDialogue *active = nullptr;
	};

	// Intermediate undo bookmarks follow surviving IDs. Row numbers returned
	// by a macro are only meaningful in the final snapshot.
	MacroSelection checkpoint_selection(std::vector<AssEntry *> const& snapshot, AutomationSelection const& previous) {
		std::set<int> ids;
		for (auto *line : previous.GetSelectedSet()) {
			ids.insert(line->Id);
		}

		MacroSelection result;
		auto *current = previous.GetActiveLine();
		AssDialogue *first = nullptr;
		AssDialogue *first_selected = nullptr;
		for (auto *entry : snapshot) {
			if (entry == nullptr || entry->Group() != AssEntryGroup::DIALOGUE) {
				continue;
			}
			auto *line = static_cast<AssDialogue *>(entry);
			if (first == nullptr) {
				first = line;
			}
			if (current != nullptr && line->Id == current->Id) {
				result.active = line;
			}
			if (ids.contains(line->Id)) {
				result.selected.insert(line);
				if (first_selected == nullptr) {
					first_selected = line;
				}
			}
		}
		if (result.active == nullptr) {
			result.active = first_selected != nullptr ? first_selected : first;
		}
		if (result.active != nullptr) {
			result.selected.insert(result.active);
		}
		return result;
	}

	AutomationInvocationOutcome LuaCommand::Run(AutomationMacroContext const& context) {
		if (context.is_current && !context.is_current())
			return AutomationInvocationOutcome::Cancelled;
		if (owner->IsMacroRunning())
			throw AutomationError("This Lua macro is already running");
		auto invocation = MakeMacroRunInvocation(cmd_name);
		std::shared_ptr<LuaWorkspaceRunRequest const> workspace_request;
		if (context.workspace_invocation_active) {
			workspace_request = (context.host ? context.host->Ui().GetWorkspaceRunRequest(invocation) : nullptr);
			if (!workspace_request || workspace_request->macro_command != cmd_name)
				throw AutomationError("Another Lua Workspace invocation is active");
		}
		if (config::automation_debug_service && config::automation_debug_service->HasLocalSession() && !workspace_request)
			throw AutomationError("Another Lua Workspace invocation is active");
		owner->SetMacroRunning(true);
		auto clear_running = agi::make_scope_exit([&] { owner->SetMacroRunning(false); });
		LuaStackcheck stackcheck(L);
		int original_offset = context.ass->Info.size() + context.ass->Styles.size() + 1;
		auto original_sel = selected_rows(context);
		int original_active = 0;
		int original_active_id = 0;
		auto *original_line = context.selection->GetActiveLine();
		if (original_line != nullptr) {
			original_active = original_line->Row + original_offset;
			original_active_id = original_line->Id;
		}
		auto host = EnsureLuaScriptHost(L, context);
		if (!workspace_request && host)
			workspace_request = host->Ui().GetWorkspaceRunRequest(invocation);
		auto *script = LuaScript::GetScriptObject(L);
		auto *previous_debug_session = script->GetDebugSession();
		if (workspace_request) {
			if (workspace_request->macro_command != cmd_name || !workspace_request->sources || !workspace_request->stop_requested)
				throw AutomationError("Invalid Lua Workspace invocation request");
			if (workspace_request->source_override) {
				auto const& override = *workspace_request->source_override;
				if (override.document_generation != context.document_generation)
					throw AutomationError("The Workspace template belongs to a different subtitle document");
				bool found = false;
				for (auto const& line : context.ass->Events)
					if (line.Id == override.dialogue_id)
						found = IsKaraokeCodeLine(line.Comment, line.Effect.get());
				if (!found)
					throw AutomationError("The Workspace target is no longer a karaoke code line");
				if (override.source.source_identity != "aegisub://lua/" + std::to_string(override.document_generation) + "/" + std::to_string(override.dialogue_id) ||
					override.source.uri != MakeLuaWorkspaceSourceUri(workspace_request->invocation_id, override.source.source_identity, override.source.revision))
					throw AutomationError("The Workspace source identity does not match its subtitle binding");
				if (auto diagnostic = ValidateLuaSource(override.source.text))
					throw AutomationError(diagnostic->message);
				workspace_request->sources->Register(override.source);
			}
			script->PrepareWorkspaceSources(*workspace_request);
		}
		auto clear_workspace_request = agi::make_scope_exit([&] {
			if (workspace_request) {
				script->GetDebugBackend()->SetWorkspaceRunRequest({});
				LuaSetWorkspaceRunRequest(L, {});
				script->SetDebugSession(previous_debug_session);
			}
		});
		if (workspace_request) {
			LuaSetWorkspaceRunRequest(L, workspace_request);
			script->SetDebugSession(workspace_request->debug_session.get());
		}
		auto observer = host ? host->Ui().BeginInvocationObservation(invocation) : nullptr;
		ScopedInvocationObservation observation(LuaScript::GetScriptObject(L), observer);
		auto debug_session = workspace_request ? std::shared_ptr<AutomationDebugSession>{} : PrepareLuaDebugSession(L, invocation);
		auto clear_debug_session = agi::make_scope_exit([&] {
			FinalizeLuaDebugSession(L, debug_session);
		});
		LuaSetAutomationRuntimeState(L, host, invocation, original_sel, original_active);
		clear_pending_edit_box_request(L);
		stackcheck.check_stack(0);

		GetFeatureFunction("run");
		auto subsobj = LuaAssFile::Create(
			L, context.ass,
			invocation.capabilities.allow_modify,
			invocation.capabilities.allow_undo);

		push_value(L, original_sel);
		push_value(L, original_active);

		auto runner = host
						  ? (workspace_request ? host->Ui().CreateWorkspaceBackgroundScriptRunner(workspace_request, Display()) : host->Ui().CreateBackgroundScriptRunner(Display()))
						  : std::unique_ptr<AutomationRunner>{};
		if (!runner)
			throw AutomationError("Automation background runner unavailable");

		auto call_outcome = AutomationInvocationOutcome::Failed;
		try {
			LuaThreadedCall(L, 3, 2, *runner, invocation, &call_outcome);
			if (workspace_request && workspace_request->stop_requested->load()) {
				call_outcome = AutomationInvocationOutcome::Cancelled;
				lua_pop(L, 2);
				throw agi::UserCancelException("Cancelled by Lua Workspace");
			}
			if (workspace_request && workspace_request->source_override && !subsobj->WorkspaceOverrideApplied()) {
				lua_pop(L, 2);
				throw AutomationError("The selected macro did not consume the Workspace template source");
			}
			if (context.is_current && !context.is_current()) {
				call_outcome = AutomationInvocationOutcome::Cancelled;
				lua_pop(L, 2);
				throw agi::UserCancelException("The Automation context is no longer current");
			}
		}
		catch (agi::UserCancelException const&) {
			observation.SetOutcome(call_outcome);
			subsobj->Cancel();
			clear_pending_edit_box_request(L);
			stackcheck.check_stack(0);
			return call_outcome;
		}
		catch (...) {
			subsobj->Cancel();
			clear_pending_edit_box_request(L);
			throw;
		}

		bool commit_started = false;
		auto cancel_uncommitted = agi::make_scope_exit([&] {
			if (!commit_started) {
				subsobj->Cancel();
				clear_pending_edit_box_request(L);
			}
		});

		auto const& final_lines = subsobj->Lines();
		auto first_final_dialogue = [&]() -> AssDialogue * {
			for (auto *entry : final_lines) {
				if (entry && entry->Group() == AssEntryGroup::DIALOGUE)
					return static_cast<AssDialogue *>(entry);
			}
			return nullptr;
		};
		auto resolve_live_active = [&]() -> AssDialogue * {
			AssDialogue *current_active = context.selection->GetActiveLine();
			AssDialogue *by_id = nullptr;
			for (auto *entry : final_lines) {
				if (!entry || entry->Group() != AssEntryGroup::DIALOGUE)
					continue;
				auto *line = static_cast<AssDialogue *>(entry);
				if (line == current_active)
					return line;
				if (!by_id && original_active_id > 0 && line->Id == original_active_id)
					by_id = line;
			}
			return by_id;
		};

		AssDialogue *active_line = nullptr;
		int active_idx = original_active;

		// Check for a new active row
		if (lua_isnumber(L, -1)) {
			active_idx = lua_tointeger(L, -1);
			if (active_idx < 1 || std::cmp_greater(active_idx, final_lines.size())) {
				get_services(L).LogError(agi::format("Active row %d is out of bounds (must be 1-%u)", active_idx, final_lines.size()));
				active_idx = original_active;
			}
		}

		stackcheck.check_stack(2);
		lua_pop(L, 1);

		std::set<AssDialogue *> new_sel;
		AssDialogue *new_active = nullptr;

		// top of stack will be selected lines array, if any was returned
		if (lua_istable(L, -1)) {
			lua_for_each(L, [&] {
				if (!lua_isnumber(L, -1))
					return;
				int cur = lua_tointeger(L, -1);
				if (cur < 1 || std::cmp_greater(cur, final_lines.size())) {
					get_services(L).LogError(agi::format("Selected row %d is out of bounds (must be 1-%u)", cur, final_lines.size()));
					throw LuaForEachBreak();
				}

				if (!final_lines[cur - 1] || typeid(*final_lines[cur - 1]) != typeid(AssDialogue)) {
					get_services(L).LogError(agi::format("Selected row %d is not a dialogue line", cur));
					throw LuaForEachBreak();
				}

				auto *diag = static_cast<AssDialogue *>(final_lines[cur - 1]);
				new_sel.insert(diag);
				if (!active_line || active_idx == cur)
					active_line = diag;
			});

			if (active_line && active_idx > 0) {
				new_active = active_line;
			}
			else {
				new_active = resolve_live_active();
				if (active_line && !new_sel.count(new_active))
					new_active = active_line;
			}
			if (new_sel.empty()) {
				if (!new_active)
					new_active = first_final_dialogue();
				if (new_active)
					new_sel.insert(new_active);
			}
		}
		else {
			lua_pop(L, 1);

			int prev = original_offset;
			auto it = final_lines.begin();
			auto advance_to_dialogue = [&] {
				while (it != final_lines.end() && (!*it || (*it)->Group() != AssEntryGroup::DIALOGUE))
					++it;
			};
			advance_to_dialogue();
			for (int row : original_sel) {
				while (row > prev && it != final_lines.end()) {
					++prev;
					++it;
					advance_to_dialogue();
				}
				if (it == final_lines.end()) break;
				auto *diag = static_cast<AssDialogue *>(*it);
				new_sel.insert(diag);
				if (row == original_active)
					new_active = diag;
			}

			if (new_sel.empty()) {
				if (auto *first = first_final_dialogue()) {
					new_active = first;
					new_sel.insert(new_active);
				}
				else
					new_active = nullptr;
			}
			else if (!new_sel.count(new_active))
				new_active = *new_sel.begin();
		}

		std::vector<std::unique_ptr<AssEntry>> deleted_lines;
		std::unique_ptr<AutomationSelection::PreparedUpdate> prepared_selection;
		bool keep_active_line = false;
		LuaAssFile::ProcessingHooks hooks;
		hooks.add_default_rows = context.selection->RequiresDefaultRows();
		hooks.prepare_selection = [&](std::vector<AssEntry *> const& snapshot, bool final) {
			auto next = final && new_active != nullptr
				? MacroSelection{.selected = std::move(new_sel), .active = new_active}
				: checkpoint_selection(snapshot, *context.selection);
			keep_active_line = next.active != nullptr && next.active == context.selection->GetActiveLine();
			prepared_selection = context.selection->PrepareSelectionAndActive(
				std::move(next.selected), next.active, final && next.active != original_line);
		};
		if (subsobj->WillRetireRowBorrows(Display())) {
			hooks.retire_row_borrows = [&] { context.selection->RetireSubtitleRowBorrows(keep_active_line); };
		}
		hooks.install_selection = [&] { prepared_selection->Install(); };
		hooks.deferred_deletes = &deleted_lines;

		commit_started = true;
		subsobj->ProcessingComplete(Display(), std::move(hooks));
		prepared_selection->Publish();
		deleted_lines.clear();

		apply_pending_edit_box_request(L, host.get());
		stackcheck.check_stack(0);
		observation.SetOutcome(AutomationInvocationOutcome::Completed);
		return AutomationInvocationOutcome::Completed;
	}

	bool LuaCommand::IsActive(AutomationMacroContext const& context) {
		if (context.is_current && !context.is_current())
			return false;
		if (context.workspace_invocation_active || owner->IsMacroRunning())
			return false;
		if (!(cmd_type & MACRO_TOGGLE)) return false;
		auto invocation = MakeMacroIsActiveInvocation(cmd_name);
		auto rows = selected_rows(context);
		int active_row = 0;
		if (auto active_line = context.selection->GetActiveLine())
			active_row = active_line->Row + context.ass->Info.size() + context.ass->Styles.size() + 1;

		LuaStackcheck stackcheck(L);

		auto host = EnsureLuaScriptHost(L, context);
		auto debug_session = PrepareLuaDebugSession(L, invocation);
		auto clear_debug_session = agi::make_scope_exit([&] {
			FinalizeLuaDebugSession(L, debug_session);
		});
		LuaSetAutomationRuntimeState(L, host, invocation, rows, active_row);
		stackcheck.check_stack(0);

		GetFeatureFunction("isactive");
		auto subsobj = LuaAssFile::Create(
			L, context.ass,
			invocation.capabilities.allow_modify,
			invocation.capabilities.allow_undo);
		push_value(L, rows);
		if (active_row)
			push_value(L, active_row);

		int err = lua_pcall(L, 3, 1, 0);
		subsobj->ProcessingComplete();

		bool result = false;
		if (err)
			get_services(L).LogWarning("Runtime error in Lua macro IsActive function:\n" + get_string(L, -1));
		else
			result = !!lua_toboolean(L, -1);

		// clean up stack (result or error message)
		stackcheck.check_stack(1);
		lua_pop(L, 1);

		return result;
	}

	// LuaFeatureFilter
	LuaExportFilter::LuaExportFilter(lua_State *L)
		: LuaFeature(L), name(check_string(L, 1)), description(get_string(L, 2)), priority(lua_tointeger(L, 3)) {
		if (!lua_isfunction(L, 4))
			error(L, "The filter processing function must be a function");

		// new table for containing the functions for this feature
		lua_createtable(L, 0, 2);

		// store processing function
		push_value(L, "run");
		lua_pushvalue(L, 4);
		lua_rawset(L, -3);

		// store config function
		push_value(L, "config");
		lua_pushvalue(L, 5);
		has_config = lua_isfunction(L, -1);
		lua_rawset(L, -3);

		// store the table in the registry
		RegisterFeature();
	}

	int LuaExportFilter::LuaRegister(lua_State *L)
	{
		auto filter = agi::make_unique<LuaExportFilter>(L);
		LuaScript::GetScriptObject(L)->QueueFilter(std::move(filter));
		return 0;
	}

	void LuaExportFilter::ValidateConfig() const {
		if (config_failed)
			throw agi::InvalidInputException(get_services(L).Translate("Could not load export filter settings.") + " " + Name());
	}

	void LuaExportFilter::ProcessSubs(AssFile *subs, std::shared_ptr<AutomationHost> host, AutomationUiAnchor anchor) {
		ValidateConfig();
		LuaStackcheck stackcheck(L);
		auto invocation = MakeExportFilterRunInvocation(Name());
		auto debug_session = PrepareLuaDebugSession(L, invocation);
		auto clear_debug_session = agi::make_scope_exit([&] {
			FinalizeLuaDebugSession(L, debug_session);
		});
		auto previous = LuaScript::GetScriptObject(L)->GetAutomationHost();
		auto restore_host = agi::make_scope_exit([&] { LuaSetAutomationHost(L, previous); });
		if (!host) host = previous;
		LuaSetAutomationRuntimeState(L, host, invocation, {}, 0);
		clear_pending_edit_box_request(L);

		GetFeatureFunction("run");
		stackcheck.check_stack(1);

		// The entire point of an export filter is to modify the file, but
		// setting undo points makes no sense
		auto subsobj = LuaAssFile::Create(
			L, subs,
			invocation.capabilities.allow_modify,
			invocation.capabilities.allow_undo);
		assert(lua_isuserdata(L, -1));
		stackcheck.check_stack(2);

		// config
		if (has_config && config_dialog) {
			int results_produced = config_dialog->LuaReadBack(L);
			assert(results_produced == 1);
			(void) results_produced;	// avoid warning on release builds
		} else {
			// no config so put an empty table instead
			lua_newtable(L);
		}
		assert(lua_istable(L, -1));
		stackcheck.check_stack(3);

		auto runner = host ? host->Ui().CreateBackgroundScriptRunner(Name(), anchor) : nullptr;
		if (!runner)
			throw AutomationError("Automation background runner unavailable");
		try {
			LuaThreadedCall(L, 2, 0, *runner, invocation);
			stackcheck.check_stack(0);
			subsobj->ProcessingComplete();
			clear_pending_edit_box_request(L);
		}
		catch (agi::UserCancelException const&) {
			subsobj->Cancel();
			clear_pending_edit_box_request(L);
			throw;
		}
	}

	std::shared_ptr<AutomationDialog> LuaExportFilter::GenerateConfigDialog(AutomationMacroContext const& context) {
		if (!has_config)
			return nullptr;
		config_dialog.reset();
		config_failed = true;
		auto invocation = MakeExportFilterConfigInvocation(Name());
		auto previous = LuaScript::GetScriptObject(L)->GetAutomationHost();
		auto restore_host = agi::make_scope_exit([&] { LuaSetAutomationHost(L, previous); });
		auto host = context.host ? context.host : previous;
		auto debug_session = PrepareLuaDebugSession(L, invocation);
		auto clear_debug_session = agi::make_scope_exit([&] {
			FinalizeLuaDebugSession(L, debug_session);
		});

		LuaSetAutomationRuntimeState(L, host, invocation, {}, 0);

		// LuaDialog reads argument 1. Do not leave a previous result below
		// the next configuration, including when model construction fails.
		int const stack_base = lua_gettop(L);
		auto restore_stack = agi::make_scope_exit([&] { lua_settop(L, stack_base); });
		GetFeatureFunction("config");

		// prepare function call
		auto subsobj = LuaAssFile::Create(
			L, context.ass,
			invocation.capabilities.allow_modify,
			invocation.capabilities.allow_undo);
		// stored options
		lua_newtable(L); // TODO, nothing for now

		// do call
		int err = lua_pcall(L, 2, 1, 0);
		subsobj->ProcessingComplete();

		if (err) {
			get_services(L).LogWarning("Runtime error in Lua config dialog function:\n" + get_string(L, -1));
			return {};
		}
		try {
			config_dialog = std::make_shared<LuaDialog>(L, false);
		}
		catch (error_tag const&) {
			get_services(L).LogWarning("Invalid Lua export configuration:\n" + get_string(L, -1));
			return {};
		}
		config_failed = false;
		return config_dialog;
	}
}

namespace Automation4 {
std::unique_ptr<AutomationScriptInstance> CreateLuaAutomationScriptInstanceForWorkspace(
	agi::fs::path const& filename, std::shared_ptr<AutomationRuntimeServices> services,
	std::shared_ptr<LuaWorkspaceRunRequest const> request, AutomationRunner& runner) {
	if (!request || !request->sources || !request->stop_requested)
		throw AutomationError("Invalid Lua Workspace script load request");
	if (request->stop_requested->load())
		throw agi::UserCancelException("Cancelled by Lua Workspace");

	std::unique_ptr<AutomationScriptInstance> candidate;
	runner.Run([&](AutomationProgress *) {
		auto previous_request = std::move(workspace_load_request);
		workspace_load_request = request;
		auto restore_request = agi::make_scope_exit([&] {
			workspace_load_request = std::move(previous_request);
		});
		candidate = CreateLuaAutomationScriptInstance(filename, services);
		if (request->stop_requested->load())
			throw agi::UserCancelException("Cancelled by Lua Workspace");
	});
	return candidate;
}

std::unique_ptr<AutomationScriptInstance> CreateLuaAutomationScriptInstance(
	agi::fs::path const& filename, std::shared_ptr<AutomationRuntimeServices> services) {
	if (agi::fs::HasExtension(filename, "lua") || agi::fs::HasExtension(filename, "moon"))
		return agi::make_unique<LuaScript>(filename, std::move(services));
	return nullptr;
}

LuaAutomationEngine::LuaAutomationEngine(std::shared_ptr<AutomationRuntimeServices> services)
	: services(std::move(services)) {}

std::string LuaAutomationEngine::EngineName() const {
	return "Lua";
}

	std::string LuaAutomationEngine::FilenamePattern() const
	{
		return "*.lua,*.moon";
	}

	bool LuaAutomationEngine::SupportsFile(agi::fs::path const& filename) const
	{
		return agi::fs::HasExtension(filename, "lua") || agi::fs::HasExtension(filename, "moon");
	}

	std::unique_ptr<AutomationScriptInstance> LuaAutomationEngine::LoadScript(agi::fs::path const& filename) const
	{
		return CreateLuaAutomationScriptInstance(filename, services);
	}

	std::unique_ptr<AutomationScriptInstance> LuaAutomationEngine::LoadScript(
		agi::fs::path const& filename, std::shared_ptr<AutomationRuntimeServices> load_services) const {
		if (load_services)
			return CreateLuaAutomationScriptInstance(filename, std::move(load_services));
		return CreateLuaAutomationScriptInstance(filename, services);
	}
}
