#include "lua_ass.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass/measure.h"
#include "../auto4_lua.h"
#include "automation_host.h"
#include <libaegisub/lua/utils.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace Automation4 {
namespace {
using namespace aegisub::measure;
using agi::lua::set_field;
std::string_view Text(lua_State *L, int index) {
	if (lua_type(L, index) != LUA_TSTRING) throw std::invalid_argument("expected_string");
	size_t length = 0;
	auto data = lua_tolstring(L, index, &length);
	return {data, length};
}
Options ReadOptions(lua_State *L, int index, std::string& provider) {
	if (!lua_istable(L, index)) throw std::invalid_argument("expected_measure_options");
	Options o;
	bool has_bounds = false, has_padding = false;
	auto choice = [&](char const *first, char const *second) {
		auto value = Text(L, -1);
		if (value != first && value != second) throw std::invalid_argument("invalid_measure_option");
		return value == second;
	};
	auto dimension = [&] {
		int value = LanguageInteger(L, -1);
		if (value <= 0) throw std::invalid_argument("invalid_dimension");
		return value;
	};
	lua_pushnil(L);
	while (lua_next(L, index)) {
		auto name = Text(L, -2);
		if (name == "provider") {
			provider = Text(L, -1);
			if (provider != "kasane" && provider != "vsfilter" && provider != "libass") throw std::invalid_argument("unsupported_provider");
		}
		else if (name == "coordinates")
			o.output = choice("script", "output");
		else if (name == "scene")
			o.isolated = choice("track", "isolated");
		else if (name == "canvas")
			o.play_canvas = choice("video", "playres");
		else if (name == "output_width")
			o.output_width = dimension();
		else if (name == "output_height")
			o.output_height = dimension();
		else if (name == "storage_width")
			o.storage_width = dimension();
		else if (name == "storage_height")
			o.storage_height = dimension();
		else if (name == "backdrop")
			o.backdrop = choice("rectangle", "glyphs") ? BackdropKind::Glyphs : BackdropKind::Rectangle;
		else if (name == "padding") {
			has_padding = true;
			if (lua_type(L, -1) != LUA_TNUMBER) throw std::invalid_argument("invalid_padding");
			o.padding = lua_tonumber(L, -1);
			if (!std::isfinite(o.padding) || std::abs(o.padding) > 32768) throw std::invalid_argument("invalid_padding");
		}
		else if (name == "detail") {
			if (Text(L, -1) != "runs") throw std::invalid_argument("invalid_measure_detail");
			o.runs = true;
		}
		else if (name == "bounds") {
			has_bounds = true;
			int count = ArrayLength(L, lua_gettop(L));
			if (count < 1 || count > 3) throw std::invalid_argument("invalid_bounds");
			o.coverage = false;
			for (int i = 1; i <= count; ++i) {
				lua_rawgeti(L, -1, i);
				auto kind = Text(L, -1);
				if (kind == "logical" && !o.logical)
					o.logical = true;
				else if (kind == "ink" && !o.ink)
					o.ink = true;
				else if (kind == "coverage" && !o.coverage)
					o.coverage = true;
				else
					throw std::invalid_argument("invalid_bound");
				lua_pop(L, 1);
			}
		}
		else
			throw std::invalid_argument("unknown_measure_option");
		lua_pop(L, 1);
	}
	if (has_padding && o.backdrop == BackdropKind::None) throw std::invalid_argument("padding_requires_backdrop");
	if ((o.runs || o.backdrop != BackdropKind::None) && !has_bounds) {
		o.logical = o.runs;
		o.ink = true;
		o.coverage = false;
	}
	if (o.play_canvas && (o.output_width || o.output_height || o.storage_width || o.storage_height)) throw std::invalid_argument("conflicting_canvas");
	return o;
}
void PushStatus(lua_State *L, Status status) {
	set_field(L, "state", status.state);
	set_field(L, "reason", status.reason);
}
void PushBound(lua_State *L, char const *name, Bound const& b, bool logical = false) {
	lua_createtable(L, 0, 7);
	PushStatus(L, b.status);
	set_field(L, "pre_transform", logical);
	if (b.rect) {
		set_field(L, "left", b.rect->left);
		set_field(L, "top", b.rect->top);
		set_field(L, "right", b.rect->right);
		set_field(L, "bottom", b.rect->bottom);
	}
	lua_setfield(L, -2, name);
}
void PushLayoutNode(lua_State *L, LayoutNode const& node, int index) {
	lua_createtable(L, 0, 11);
	set_field(L, "index", index);
	PushBound(L, "logical", node.logical, true);
	PushBound(L, "ink", node.ink);
	if (node.metrics) {
		set_field(L, "advance", node.metrics->advance);
		set_field(L, "baseline", node.metrics->baseline);
		set_field(L, "ascent", node.metrics->ascent);
		set_field(L, "descent", node.metrics->descent);
	}
	lua_createtable(L, static_cast<int>(node.source_spans.size()), 0);
	int i = 0;
	for (auto const& span : node.source_spans) {
		lua_createtable(L, 0, 2);
		set_field(L, "start", span.start);
		set_field(L, "length", span.length);
		if (span.escape) set_field(L, "escape", true);
		if (span.line_break) set_field(L, "line_break", true);
		if (span.trimmed) set_field(L, "trimmed", true);
		lua_rawseti(L, -2, ++i);
	}
	lua_setfield(L, -2, "source_spans");
}
void PushLayout(lua_State *L, Layout const& layout) {
	lua_createtable(L, 0, 4);
	PushStatus(L, layout.status);
	if (std::string_view(layout.status.state) == "ok") {
		lua_createtable(L, static_cast<int>(layout.lines.size()), 0);
		int i = 0;
		for (auto const& line : layout.lines) {
			PushLayoutNode(L, line, ++i);
			lua_rawseti(L, -2, i);
		}
		lua_setfield(L, -2, "lines");
		lua_createtable(L, static_cast<int>(layout.runs.size()), 0);
		i = 0;
		for (auto const& run : layout.runs) {
			PushLayoutNode(L, run.node, ++i);
			set_field(L, "line_index", run.line_index);
			set_field(L, "content", run.content);
			set_field(L, "mapping", run.mapping);
			lua_rawseti(L, -2, i);
		}
		lua_setfield(L, -2, "runs");
	}
	lua_setfield(L, -2, "layout");
}
void PushSample(lua_State *L, Sample const& s, Options const& o, std::string const& provider) {
	lua_createtable(L, 0, 20);
	PushStatus(L, s.status);
	set_field(L, "video_ms", s.video_ms);
	set_field(L, "requested_provider", provider);
	set_field(L, "provider", provider == "libass" ? "libass" : "kasane");
	set_field(L, "scene", o.isolated ? "isolated" : "track");
	set_field(L, "coordinates", o.output ? "output" : "script");
	set_field(L, "fonts", o.external_fonts ? "unsupported" : "system");
	auto size = [&](char const *name, int value) { if (value > 0) set_field(L, name, value); };
	size("output_width", o.output_width);
	size("output_height", o.output_height);
	size("storage_width", o.storage_width);
	size("storage_height", o.storage_height);
	size("play_width", o.play_width);
	size("play_height", o.play_height);
	size("layout_width", o.layout_width);
	size("layout_height", o.layout_height);
	if (o.output_width > 0 && o.output_height > 0) set_field(L, "display_aspect", static_cast<double>(o.output_width) / o.output_height);
	if (s.lines) set_field(L, "lines", static_cast<int>(*s.lines));
	if (s.lines && (o.logical || o.ink)) {
		lua_createtable(L, static_cast<int>(s.line_bounds.size()), 0);
		int i = 0;
		for (auto const& line : s.line_bounds) {
			lua_createtable(L, 0, 2);
			if (o.logical) PushBound(L, "logical", line.logical, true);
			if (o.ink) PushBound(L, "ink", line.ink);
			lua_rawseti(L, -2, ++i);
		}
		lua_setfield(L, -2, "line_bounds");
	}
	if (o.logical) PushBound(L, "logical", s.logical, true);
	if (o.ink) PushBound(L, "ink", s.ink);
	if (o.coverage) PushBound(L, "coverage", s.coverage);
	if (s.layout) PushLayout(L, *s.layout);
	if (s.backdrop) {
		lua_createtable(L, 0, 3);
		PushStatus(L, s.backdrop->status);
		if (!s.backdrop->path.empty()) set_field(L, "path", s.backdrop->path);
		lua_setfield(L, -2, "backdrop");
	}
}
}
int LuaAssFile::LuaAssMeasure(lua_State *L) { return Measure(L, false); }
int LuaAssFile::LuaAssMeasureBatch(lua_State *L) { return Measure(L, true); }
int LuaAssFile::Measure(lua_State *L, bool batch) {
	int args = batch ? 2 : 3;
	if (lua_gettop(L) != args) throw std::invalid_argument("expected_measure_arguments");
	std::string provider = "kasane";
	auto o = ReadOptions(L, args, provider);
	int count = batch ? ArrayLength(L, 1) : 1;
	std::vector<Sample> samples;
	samples.reserve(count);
	for (int i = 0; i < count; ++i) {
		if (batch) {
			lua_rawgeti(L, 1, i + 1);
			if (ArrayLength(L, args + 1) != 2) throw std::invalid_argument("expected_measure_pair");
			lua_rawgeti(L, args + 1, 1);
			lua_rawgeti(L, args + 1, 2);
		}
		auto index = LanguageInteger(L, batch ? -2 : 1);
		if (index < 1 || static_cast<size_t>(index) > lines.size() || !dynamic_cast<AssDialogue const *>(lines[index - 1])) throw std::invalid_argument("expected_dialogue");
		samples.push_back({.index = index, .video_ms = LanguageInteger(L, batch ? -1 : 2)});
		if (batch) lua_pop(L, 3);
	}
	if (!count) {
		lua_newtable(L);
		return 1;
	}
	if (!o.play_canvas && !o.output_width && !o.output_height && !o.storage_width && !o.storage_height && automation_host && automation_host->HasProjectContext()) {
		if (auto video = automation_host->Media().TryGetVideoInfo()) {
			o.storage_width = video->width;
			o.storage_height = video->height;
			o.output_height = video->height;
			auto width = video->height * video->aspect_ratio;
			if (width >= 1 && width <= INT32_MAX) o.output_width = static_cast<int>(std::round(width));
		}
	}
	o.external_fonts = AssMeasurementService::HasExternalFonts(*ass);
	AssFile snapshot;
	CaptureLanguageDefinitions(snapshot);
	for (size_t i = 0; i < lines.size(); ++i) {
		if (auto row = dynamic_cast<AssDialogue const *>(lines[i])) {
			auto copy = new AssDialogue(static_cast<AssDialogueBase const&>(*row));
			copy->Id = static_cast<int>(i + 1);
			snapshot.Events.push_back(*copy);
		}
	}
	lua_getfield(L, LUA_REGISTRYINDEX, "progress_sink");
	auto progress = lua_isnil(L, -1) ? nullptr : LuaProgressSink::GetObjPointer(L, -1);
	lua_pop(L, 1);
	AssMeasurementService service(provider == "libass" ? Backend::Libass : Backend::Kasane);
	o = service.MeasureBatch(snapshot, o, samples, [progress] {
		if (progress && progress->IsCancelled()) throw std::runtime_error("cancelled");
	});
	if (batch) lua_createtable(L, count, 0);
	for (int i = 0; i < count; ++i) {
		PushSample(L, samples[i], o, provider);
		if (batch) lua_rawseti(L, -2, i + 1);
	}
	return 1;
}
}
