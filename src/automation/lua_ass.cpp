#include "lua_ass.h"
#include "../ass/document_edit.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include <bit>
#include <libaegisub/lua/utils.h>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>

namespace Automation4 {
namespace {
using namespace aegisub::ass;
using namespace agi::lua;
constexpr char document[] = "aegisub.ass.document";
constexpr char node[] = "aegisub.ass.tag";
constexpr char plan[] = "aegisub.ass.edit";

std::string_view String(lua_State *L, int index) {
	if (lua_type(L, index) != LUA_TSTRING) throw std::invalid_argument("expected_string");
	size_t size = 0;
	auto bytes = lua_tolstring(L, index, &size);
	return {bytes, size};
}
double Number(lua_State *L, int index) {
	if (lua_type(L, index) != LUA_TNUMBER) throw std::invalid_argument("expected_number");
	return lua_tonumber(L, index);
}
void Push(lua_State *L, std::string_view text) { lua_pushlstring(L, text.data(), text.size()); }
void Span(lua_State *L, TextSpan span) {
	lua_createtable(L, 0, 2);
	set_field(L, "start", span.start);
	set_field(L, "length", span.length);
}
int Parse(lua_State *L) {
	make<Snapshot>(L, document, ParseDialogueText(std::string(String(L, 1))));
	return 1;
}
int Serialize(lua_State *L) {
	Push(L, get<Snapshot>(L, 1, document)->Source());
	return 1;
}
template <auto convert>
int Offset(lua_State *L) {
	auto const& tree = *get<Snapshot>(L, 1, document);
	auto const offset = Number(L, 2);
	if (!std::isfinite(offset) || offset != std::trunc(offset)) {
		throw std::invalid_argument("expected_integer");
	}
	// The UTF-8 byte count bounds both units before conversion to size_t.
	if (offset < 0 || offset > static_cast<double>(tree.Source().size())) {
		throw std::invalid_argument("invalid_text_offset");
	}
	auto const result = (tree.*convert)(static_cast<size_t>(offset));
	if (!result) {
		throw std::invalid_argument("invalid_text_offset");
	}
	push_value(L, *result);
	return 1;
}
int Blocks(lua_State *L) {
	auto const& tree = *get<Snapshot>(L, 1, document);
	constexpr char const *kinds[] = {"text", "override", "comment", "drawing", "error"};
	lua_newtable(L);
	int i = 0;
	for (auto const& block : tree.Blocks()) {
		lua_createtable(L, 0, 3);
		set_field(L, "kind", kinds[static_cast<size_t>(block.kind)]);
		Span(L, block.span);
		lua_setfield(L, -2, "span");
		Push(L, tree.Slice(block.span));
		lua_setfield(L, -2, "raw");
		lua_rawseti(L, -2, ++i);
	}
	return 1;
}
void PushDiagnostics(lua_State *L, std::span<Issue const> issues) {
	lua_newtable(L);
	int i = 0;
	for (auto const& issue : issues) {
		lua_createtable(L, 0, 5);
		Push(L, issue.Category());
		lua_setfield(L, -2, "category");
		Push(L, issue.Severity());
		lua_setfield(L, -2, "severity");
		Push(L, issue.code);
		lua_setfield(L, -2, "code");
		Span(L, issue.span);
		lua_setfield(L, -2, "span");
		if (issue.related) {
			lua_newtable(L);
			Span(L, *issue.related);
			lua_rawseti(L, -2, 1);
			lua_setfield(L, -2, "related_spans");
		}
		lua_rawseti(L, -2, ++i);
	}
}
int Diagnostics(lua_State *L) {
	PushDiagnostics(L, get<Snapshot>(L, 1, document)->Diagnostics());
	return 1;
}
int Field(lua_State *L) {
	auto const& handle = get<TagHandle>(L, 1, node);
	auto const& tree = *handle.tree;
	auto const& tag = tree.Tags().at(handle.index);
	auto key = String(L, 2);
	constexpr char const *states[] = {"valid", "empty", "invalid", "opaque"};
	if (key == "name")
		Push(L, tree.Slice(tag.name));
	else if (key == "raw")
		Push(L, tree.Slice(tag.span));
	else if (key == "raw_value")
		Push(L, tree.Slice(tag.argument));
	else if (key == "parent" && tag.parent)
		make<TagHandle>(L, node, TagHandle{.tree = handle.tree, .index = *tag.parent});
	else if (key == "parameters") {
		lua_newtable(L);
		int index = 0;
		for (auto const& parameter : SourceParameters(tree, tag)) {
			lua_createtable(L, 0, 6);
			Push(L, parameter.type);
			lua_setfield(L, -2, "type");
			Push(L, parameter.role);
			lua_setfield(L, -2, "role");
			Push(L, parameter.unit);
			lua_setfield(L, -2, "unit");
			set_field(L, "status", states[static_cast<size_t>(parameter.status)]);
			if (parameter.value) set_field(L, "value", *parameter.value);
			Span(L, parameter.span);
			lua_setfield(L, -2, "span");
			lua_rawseti(L, -2, ++index);
		}
	}
	else if (key == "arguments") {
		lua_createtable(L, static_cast<int>(tag.slots.size()), 0);
		int index = 0;
		for (auto slot : tag.slots) {
			Push(L, tree.Slice(slot));
			lua_rawseti(L, -2, ++index);
		}
	}
	else if (key == "span")
		Span(L, tag.span);
	else if (key == "value_span")
		Span(L, tag.argument);
	else if (key == "block_index")
		push_value(L, tag.block + 1);
	else if (key == "in_transform")
		push_value(L, tag.parent.has_value());
	else if (key == "status")
		push_value(L, states[static_cast<size_t>(tag.value.status)]);
	else if (key == "value" && tag.value.number)
		push_value(L, *tag.value.number);
	else
		lua_pushnil(L);
	return 1;
}
template <bool first>
int Query(lua_State *L) {
	auto const& tree = get<Snapshot>(L, 1, document);
	std::optional<std::string_view> name;
	if (first || !lua_isnoneornil(L, 2)) name = String(L, 2);
	std::optional<size_t> block;
	std::optional<bool> nested = false;
	if (!lua_isnoneornil(L, 3)) {
		if (!lua_istable(L, 3)) throw std::invalid_argument("expected_options");
		lua_pushnil(L);
		while (lua_next(L, 3)) {
			auto key = String(L, -2);
			if (key == "block") {
				if (lua_type(L, -1) == LUA_TNUMBER) {
					auto n = Number(L, -1);
					if (!(n >= 1 && n <= 2147483647 && std::trunc(n) == n)) throw std::invalid_argument("invalid_block");
					block = static_cast<size_t>(n) - 1;
				}
				else if (String(L, -1) == "initial")
					block = 0;
				else if (String(L, -1) != "all")
					throw std::invalid_argument("invalid_block");
			}
			else if (key == "transform") {
				auto mode = String(L, -1);
				if (mode == "include")
					nested.reset();
				else if (mode == "only")
					nested = true;
				else if (mode != "exclude")
					throw std::invalid_argument("invalid_transform_option");
			}
			else
				throw std::invalid_argument("invalid_option");
			lua_pop(L, 1);
		}
	}
	TagQuery query{.name = name, .block = block, .nested = nested};
	if constexpr (first) {
		auto hit = FindTag(tree, query);
		if (hit)
			make<TagHandle>(L, node, *hit);
		else
			lua_pushnil(L);
		return 1;
	}
	lua_newtable(L);
	int count = 0;
	for (size_t i = 0; i < tree->Tags().size(); ++i) {
		auto const& tag = tree->Tags()[i];
		if (!query.Matches(*tree, tag)) continue;
		make<TagHandle>(L, node, TagHandle{.tree = tree, .index = i});
		lua_rawseti(L, -2, ++count);
	}
	return 1;
}
constexpr char built[] = "aegisub.ass.built";
constexpr char anchor[] = "aegisub.ass.anchor";
std::vector<BuiltTag> Items(lua_State *L, int index) {
	if (!lua_istable(L, index)) return {get<BuiltTag>(L, index, built)};
	int count = ArrayLength(L, index);
	if (!count) throw std::invalid_argument("empty_tag_list");
	std::vector<BuiltTag> result;
	for (int i = 0; i < count; ++i) {
		lua_rawgeti(L, index, i + 1);
		result.push_back(get<BuiltTag>(L, -1, built));
		lua_pop(L, 1);
	}
	return result;
}
int Override(lua_State *L) {
	if (lua_gettop(L) != 1 || !lua_istable(L, 1)) throw std::invalid_argument("expected_tag_list");
	Push(L, BuildOverride(Items(L, 1)));
	return 1;
}
int Construct(lua_State *L) {
	auto name = String(L, lua_upvalueindex(1));
	if (name == "fn" || name == "r") {
		int count = lua_gettop(L);
		if (count != 1 && !(name == "r" && count == 0)) throw std::invalid_argument("invalid_tag_arguments");
		make<BuiltTag>(L, built, BuildTextTag(name, count ? String(L, 1) : std::string_view{}));
		return 1;
	}
	std::vector<double> args;
	std::vector<BuiltTag> children;
	int first = 1;
	if (name == "color" || (name == "alpha" && lua_gettop(L) == 2)) {
		constexpr std::string_view colors[] = {"1c", "2c", "3c", "4c"};
		constexpr std::string_view alphas[] = {"1a", "2a", "3a", "4a"};
		int channel = LanguageInteger(L, 1);
		if (channel < 1 || channel > 4) throw std::invalid_argument("invalid_channel");
		name = (name == "color" ? colors : alphas)[channel - 1];
		++first;
	}
	if (name == "transform") {
		if (lua_gettop(L) < 3 || lua_gettop(L) > 4 || !lua_istable(L, 3)) throw std::invalid_argument("invalid_transform");
		name = "t";
		children = Items(L, 3);
	}
	for (int i = first; i <= lua_gettop(L); ++i)
		if (name != "t" || i != 3) args.push_back(Number(L, i));
	make<BuiltTag>(L, built, BuildTag(name, args, children));
	return 1;
}
void Constructors(lua_State *L) {
	lua_newtable(L);
	for (auto const& def : Definitions()) {
		if (!def.Constructible() || (def.name.front() >= '1' && def.name.front() <= '4')) continue;
		auto key = def.name == "c" ? "color" : def.name == "t" ? "transform" : def.name.data();
		lua_pushstring(L, key);
		lua_pushcclosure(L, exception_wrapper<Construct>, 1);
		lua_setfield(L, -2, key);
	}
	lua_setfield(L, -2, "tag");
}
int UnitField(lua_State *L) {
	auto const& a = get<SourceAnchor>(L, 1, anchor);
	auto key = String(L, 2);
	if (key == "span")
		Span(L, a.span);
	else if (key == "raw")
		Push(L, a.tree->Slice(a.span));
	else if (key == "kind")
		Push(L, a.kind);
	else
		lua_pushnil(L);
	return 1;
}
int Units(lua_State *L) {
	auto units = TextUnits(get<Snapshot>(L, 1, document));
	lua_createtable(L, static_cast<int>(units.size()), 0);
	int index = 0;
	for (auto& a : units) {
		make<SourceAnchor>(L, anchor, std::move(a));
		lua_rawseti(L, -2, ++index);
	}
	return 1;
}
int BlockAt(lua_State *L) {
	auto const& tree = get<Snapshot>(L, 1, document);
	int index = LanguageInteger(L, 2);
	if (index < 1 || static_cast<size_t>(index) > tree->Blocks().size() || tree->Blocks()[index - 1].kind != BlockKind::Override) throw std::invalid_argument("invalid_block");
	make<SourceAnchor>(L, anchor, SourceAnchor{.tree = tree, .span = tree->Blocks()[index - 1].span, .kind = "override"});
	return 1;
}
template <Placement P>
int Write(lua_State *L) {
	auto& edit = get<StructuredEdit>(L, 1, plan);
	if (luaL_testudata(L, 2, anchor))
		edit.Write(get<SourceAnchor>(L, 2, anchor), P, Items(L, 3));
	else
		edit.Write(get<TagHandle>(L, 2, node), P, Items(L, 3));
	return 0;
}
int Edit(lua_State *L) {
	make<StructuredEdit>(L, plan, get<Snapshot>(L, 1, document));
	return 1;
}
int Set(lua_State *L) {
	get<StructuredEdit>(L, 1, plan).SetValue(get<TagHandle>(L, 2, node), Number(L, 3));
	return 0;
}
int SetArgument(lua_State *L) {
	int slot = LanguageInteger(L, 3);
	if (slot < 1 || lua_gettop(L) != 4) throw std::invalid_argument("invalid_tag_arguments");
	get<StructuredEdit>(L, 1, plan).SetArgument(get<TagHandle>(L, 2, node), static_cast<size_t>(slot), Number(L, 4));
	return 0;
}
int Remove(lua_State *L) {
	get<StructuredEdit>(L, 1, plan).Remove(get<TagHandle>(L, 2, node));
	return 0;
}
int Prepend(lua_State *L) {
	get<StructuredEdit>(L, 1, plan).Prepend(String(L, 2), Number(L, 3));
	return 0;
}
int Apply(lua_State *L) {
	Push(L, get<StructuredEdit>(L, 1, plan).Apply());
	return 1;
}
template <typename T>
void Metatable(lua_State *L, char const *key) {
	luaL_newmetatable(L, key);
	lua_pushboolean(L, 0);
	lua_setfield(L, -2, "__metatable");
	lua_pushcfunction(L, [](lua_State *state) {
		std::destroy_at(static_cast<T *>(lua_touserdata(state, 1)));
		return 0;
	});
	lua_setfield(L, -2, "__gc");
}
int Open(lua_State *L) {
	Metatable<Snapshot>(L, document);
	lua_newtable(L);
	set_field<Serialize>(L, "serialize");
	set_field<Offset<&SyntaxTree::Utf16Offset>>(L, "utf16_offset");
	set_field<Offset<&SyntaxTree::ByteOffset>>(L, "byte_offset");
	set_field<Blocks>(L, "blocks");
	set_field<BlockAt>(L, "block");
	set_field<Units>(L, "text_units");
	set_field<Diagnostics>(L, "diagnostics");
	set_field<Query<false>>(L, "tags");
	set_field<Query<true>>(L, "find");
	set_field<Edit>(L, "edit");
	lua_setfield(L, -2, "__index");
	lua_pop(L, 1);
	Metatable<TagHandle>(L, node);
	set_field<Field>(L, "__index");
	lua_pop(L, 1);
	Metatable<BuiltTag>(L, built);
	lua_pop(L, 1);
	Metatable<SourceAnchor>(L, anchor);
	set_field<UnitField>(L, "__index");
	lua_pop(L, 1);
	Metatable<StructuredEdit>(L, plan);
	lua_newtable(L);
	set_field<Set>(L, "set_value");
	set_field<SetArgument>(L, "set_argument");
	set_field<Remove>(L, "remove");
	set_field<Prepend>(L, "prepend_tag");
	set_field<Write<Placement::Before>>(L, "insert_before");
	set_field<Write<Placement::After>>(L, "insert_after");
	set_field<Write<Placement::Replace>>(L, "replace");
	set_field<Write<Placement::Append>>(L, "append");
	set_field<Apply>(L, "apply");
	lua_setfield(L, -2, "__index");
	lua_pop(L, 1);
	lua_newtable(L);
	set_field<Override>(L, "override");
	Constructors(L);
	set_field<Parse>(L, "parse");
	return 1;
}
}
int LanguageInteger(lua_State *L, int index) {
	auto n = Number(L, index);
	if (!(n >= INT32_MIN && n <= INT32_MAX && n == std::trunc(n))) throw std::invalid_argument("expected_integer");
	return static_cast<int>(n);
}
namespace {
constexpr std::pair<Target, std::string_view> models[] = {
	{Target::Libass, "libass"}, {Target::VSFilter, "VSFilter"}, {Target::VSFilterMod, "VSFilterMod"}};
Target Model(lua_State *L, int index) {
	auto name = String(L, index);
	for (auto const& [target, model] : models) {
		if (name == model) {
			return target;
		}
	}
	throw std::invalid_argument("unsupported_target");
}
void CheckByte(AssDialogue const& row, int byte) {
	if (byte < 0 || static_cast<size_t>(byte) > row.Text.get().size()) {
		throw std::invalid_argument("outside_source");
	}
}
TagDefinition const *QueryField(lua_State *L, int index, int byte, AssDialogue const& row) {
	auto const *def = Lookup(String(L, index));
	if (def == nullptr || !std::has_single_bit(def->writes)) {
		throw std::invalid_argument("expected_single_field");
	}
	CheckByte(row, byte);
	return def;
}

struct QuerySize {
	int width = 0, height = 0;
};
QuerySize StorageSize(lua_State *L, int index) {
	QuerySize size{.width = LanguageInteger(L, index), .height = LanguageInteger(L, index + 1)};
	if (size.width <= 0 || size.height <= 0) {
		throw std::invalid_argument("invalid_storage_size");
	}
	return size;
}
Evaluation QueryAt(EventSnapshot const& event, int time, QuerySize size) {
	if (size.width == 0) {
		return event.At(time);
	}
	if (event.context.play_width <= 0 || event.context.play_height <= 0) {
		throw std::invalid_argument("missing_resolution");
	}
	auto projected = event;
	projected.context.storage_width = size.width;
	projected.context.storage_height = size.height;
	return projected.At(time);
}

void PushMotionAndTexture(lua_State *L, Evaluation const& evaluation, Explanation const& point) {
	if (point.texture) {
		Push(L, evaluation.tree->Slice(point.texture->filename));
		lua_setfield(L, -2, "filename");
		set_field(L, "dx", point.texture->x);
		set_field(L, "dy", point.texture->y);
	}
	if (point.jitter) {
		set_field(L, "period_ms", point.jitter->period / 10000.);
		set_field(L, "seed", point.jitter->seed);
	}
	if (point.jitter_offset) {
		set_field(L, "dx", (*point.jitter_offset)[0]);
		set_field(L, "dy", (*point.jitter_offset)[1]);
	}
}

void PushGeometry(lua_State *L, Evaluation const& evaluation, Explanation const& point, Fields fields) {
	auto coordinates = [&](char const *name, auto const& values) {
		lua_newtable(L);
		int index = 0;
		for (double coordinate : values) {
			lua_pushnumber(L, coordinate);
			lua_rawseti(L, -2, ++index);
		}
		lua_setfield(L, -2, name);
	};
	if (point.distortion) {
		coordinates("corners", point.distortion->corners);
	}
	if (point.gradient) {
		coordinates("corners", point.gradient->corners);
	}
	if (fields == field::Position) {
		if (auto xyz = evaluation.AuthoredPosition3D()) {
			coordinates("authored_xyz", *xyz);
		}
	}
	if (point.value.state == ValueState::Known && (fields == field::Position || fields == field::Origin)) {
		auto const anchor = fields == field::Position ? point.position : evaluation.OriginPoint();
		if (anchor) {
			set_field(L, "x", anchor->x);
			set_field(L, "y", anchor->y);
		}
	}
	if (fields == field::Clip) {
		if (auto mask = evaluation.VectorClip()) {
			Span(L, mask->path);
			lua_setfield(L, -2, "vector_span");
			Push(L, evaluation.tree->Slice(mask->path));
			lua_setfield(L, -2, "vector_path");
			set_field(L, "vector_scale", mask->scale);
			set_field(L, "vector_inverse", mask->inverse);
			if (mask->offset) {
				set_field(L, "dx", mask->offset->x);
				set_field(L, "dy", mask->offset->y);
			}
		}
		if (auto rect = evaluation.RectangleClip()) {
			coordinates("rectangle", rect->coordinates);
			set_field(L, "rectangle_inverse", rect->inverse);
		}
		if (auto grid = evaluation.RectangleClipGrid()) {
			coordinates("rectangle_grid", grid->coordinates);
		}
	}
}

char const *StateName(ValueState state) {
	static constexpr char const *states[]{"known", "missing_context", "unsupported", "ambiguous", "invalid"};
	return states[static_cast<size_t>(state)];
}

void PushImpactRange(lua_State *L, ImpactRange const& range) {
	static constexpr char const *coverage[] = {"static", "point", "unresolved"};
	Span(L, range.text);
	set_field(L, "state", StateName(range.state));
	set_field(L, "coverage", coverage[static_cast<size_t>(range.coverage)]);
	Push(L, range.reason);
	lua_setfield(L, -2, "reason");
	Push(L, FieldDefinition(range.field).name);
	lua_setfield(L, -2, "field");
	if (range.start_cs) {
		set_field(L, "start_cs", *range.start_cs);
	}
	if (range.end_cs) {
		set_field(L, "end_cs", *range.end_cs);
	}
}

void PushSample(lua_State *L, Evaluation const& evaluation, int byte, TagDefinition const *def) {
	lua_newtable(L);
	if (auto point = evaluation.Sample(byte, def->writes)) {
		set_field(L, "start", point->text.start);
		set_field(L, "length", point->text.length);
		auto const& value = point->value;
		set_field(L, "state", StateName(value.state));
		if (value.number) {
			set_field(L, "value", *value.number);
		}
		if (point->start_cs) {
			set_field(L, "start_cs", *point->start_cs);
		}
		if (point->end_cs) {
			set_field(L, "end_cs", *point->end_cs);
		}
		if (point->decoded_text) {
			set_field(L, "decoded_text", *point->decoded_text);
		}
		PushMotionAndTexture(L, evaluation, *point);
		PushGeometry(L, evaluation, *point, def->writes);
		if (!value.family.get().empty()) {
			set_field(L, "family", value.family.get());
		}
		Push(L, value.reason);
		lua_setfield(L, -2, "reason");
		Push(L, point->unit);
		lua_setfield(L, -2, "unit");
		lua_newtable(L);
		int i = 0;
		for (auto node_index : point->inputs) {
			Span(L, evaluation.tree->Tags().at(node_index).span);
			lua_rawseti(L, -2, ++i);
		}
		lua_setfield(L, -2, "inputs");
	}
	PushDiagnostics(L, DiagnosticsAt(evaluation, byte));
	lua_setfield(L, -2, "diagnostics");
}
}

int ArrayLength(lua_State *L, int index) {
	if (!lua_istable(L, index)) {
		throw std::invalid_argument("expected_query_array");
	}
	int count = 0;
	lua_pushnil(L);
	while (lua_next(L, index) != 0) {
		if (LanguageInteger(L, -2) < 1 || count == INT32_MAX) {
			throw std::invalid_argument("expected_query_array");
		}
		++count;
		lua_pop(L, 1);
	}
	return count;
}

int AssQuery(lua_State *L, AssFile& file) {
	auto const& row = file.Events.front();
	auto count = lua_gettop(L);
	if (count != 5 && count != 7) {
		throw std::invalid_argument("expected_query_arguments");
	}
	auto target = Model(L, 2);
	auto time = LanguageInteger(L, 3);
	auto byte = LanguageInteger(L, 4);
	auto const *def = QueryField(L, 5, byte, row);
	auto size = count == 7 ? StorageSize(L, 6) : QuerySize{};
	auto event = InspectEvent(file, row, ParseDialogueText(row.Text.get()), target);
	PushSample(L, QueryAt(event, time, size), byte, def);
	return 1;
}

int AssQueryBatch(lua_State *L, AssFile& file, std::span<AssEntry *const> lines) {
	int count = lua_gettop(L);
	if (count != 2 && count != 4) {
		throw std::invalid_argument("expected_query_arguments");
	}
	auto target = Model(L, 1);
	auto size = count == 4 ? StorageSize(L, 3) : QuerySize{};
	auto length = ArrayLength(L, 2);
	struct Request {
		AssDialogue const *row;
		int time, byte;
		TagDefinition const *definition;
	};
	std::vector<Request> requests;
	requests.reserve(length);
	std::map<int, AssDialogue const *> captured;
	for (int i = 0; i < length; ++i) {
		lua_rawgeti(L, 2, i + 1);
		if (ArrayLength(L, count + 1) != 4) {
			throw std::invalid_argument("expected_query_arguments");
		}
		for (int field = 1; field <= 4; ++field) {
			lua_rawgeti(L, count + 1, field);
		}
		auto index = LanguageInteger(L, -4);
		if (index < 1 || static_cast<size_t>(index) > lines.size()) {
			throw std::invalid_argument("outside_document");
		}
		auto const *row = dynamic_cast<AssDialogue const *>(lines[index - 1]);
		if (row == nullptr) {
			throw std::invalid_argument("expected_dialogue");
		}
		auto time = LanguageInteger(L, -3);
		auto byte = LanguageInteger(L, -2);
		auto const *def = QueryField(L, -1, byte, *row);
		auto [copy, inserted] = captured.try_emplace(row->Id);
		if (inserted) {
			file.Events.push_back(*new AssDialogue(static_cast<AssDialogueBase const&>(*row)));
			copy->second = &file.Events.back();
		}
		requests.push_back({.row = copy->second, .time = time, .byte = byte, .definition = def});
		lua_pop(L, 5);
	}
	EventCapture capture(file);
	lua_createtable(L, length, 0);
	int slot = 0;
	// Adjacent samples share one immutable evaluation. Keep request and error order
	// without retaining a result for every timestamp in a long batch.
	auto request = requests.cbegin();
	while (request != requests.cend()) {
		auto const& first = *request;
		auto event = capture.Capture(*first.row, ParseDialogueText(first.row->Text.get()), target);
		auto const evaluation = QueryAt(event, first.time, size);
		do {
			PushSample(L, evaluation, request->byte, request->definition);
			lua_rawseti(L, -2, ++slot);
			++request;
		} while (request != requests.cend() && request->row == first.row && request->time == first.time);
	}
	return 1;
}
int AssImpact(lua_State *L, AssFile& file) {
	auto const count = lua_gettop(L);
	if (count != 4 && count != 6) {
		throw std::invalid_argument("expected_query_arguments");
	}
	auto const& row = file.Events.front();
	auto const target = Model(L, 2);
	auto const time = LanguageInteger(L, 3);
	auto const byte = LanguageInteger(L, 4);
	CheckByte(row, byte);
	auto const size = count == 6 ? StorageSize(L, 5) : QuerySize{};
	auto const event = InspectEvent(file, row, ParseDialogueText(row.Text.get()), target);
	auto const hover = HoverAt(QueryAt(event, time, size), byte);
	if (!hover) {
		lua_pushnil(L);
		return 1;
	}
	auto const& impact = hover->impact;
	lua_newtable(L);
	Push(L, hover->definition->name);
	lua_setfield(L, -2, "name");
	Span(L, hover->tree->Tags().at(hover->node).span);
	lua_setfield(L, -2, "span");
	set_field(L, "state", StateName(impact.state));
	set_field(L, "time_dependent", impact.time_dependent);
	set_field(L, "no_effect", impact.NoEffect());
	lua_newtable(L);
	int index = 0;
	for (auto const& range : impact.ranges) {
		PushImpactRange(L, range);
		lua_rawseti(L, -2, ++index);
	}
	lua_setfield(L, -2, "ranges");
	return 1;
}

int AssReferences(lua_State *L, AssFile& file, std::span<AssEntry *const> lines) {
	if (lua_gettop(L) != 2) {
		throw std::invalid_argument("expected_query_arguments");
	}
	auto const index = LanguageInteger(L, 1);
	auto const target = Model(L, 2);
	if (index < 1 || static_cast<size_t>(index) > lines.size()) {
		throw std::invalid_argument("outside_document");
	}
	if (dynamic_cast<AssStyle const *>(lines[index - 1]) == nullptr) {
		throw std::invalid_argument("expected_style");
	}
	// A row index identifies one definition even when several styles share a name.
	int ordinal = 0;
	std::map<int, size_t> indices;
	for (size_t i = 0; i < lines.size(); ++i) {
		if (auto const *row = dynamic_cast<AssDialogue const *>(lines[i])) {
			file.Events.push_back(*new AssDialogue(static_cast<AssDialogueBase const&>(*row)));
			indices.emplace(row->Id, i + 1);
		}
		else if (i + 1 < static_cast<size_t>(index) && dynamic_cast<AssStyle const *>(lines[i]) != nullptr) {
			++ordinal;
		}
	}
	auto const snapshot = Workspace{}.Update(file, 0, 0, target);
	lua_newtable(L);
	if (auto it = snapshot->references.find(ordinal); it != snapshot->references.end()) {
		int slot = 0;
		for (auto id : it->second) {
			push_value(L, indices.at(id));
			lua_rawseti(L, -2, ++slot);
		}
	}
	return 1;
}

namespace {
EditBatch PlanPreview(lua_State *L, AssFile& file) {
	auto const& row = file.Events.front();
	auto start = LanguageInteger(L, 2), length = LanguageInteger(L, 3);
	if (start < 0 || length <= 0) throw std::invalid_argument("outside_grant");
	if (lua_gettop(L) < 6 || lua_gettop(L) > 7) throw std::invalid_argument("expected_preview_targets");
	std::vector<Target> targets;
	for (int i = 6; i <= lua_gettop(L); ++i) targets.push_back(Model(L, i));
	LineVersion version{.line = row.Id};
	ScalarRequest request{.line = row.Id, .source = row.Text.get(), .text = {.start = static_cast<size_t>(start), .length = static_cast<size_t>(length)}, .name = std::string(String(L, 4)), .argument = std::string(String(L, 5))};
	ScalarGrant grant{.version = version, .allowed = request.text, .name = request.name};
	return PlanScalars(file, version, std::move(targets), {&version.line, 1}, {&grant, 1}, {&request, 1});
}

int Denied(lua_State *L, char const *reason) {
	lua_createtable(L, 0, 2);
	set_field(L, "allowed", false);
	set_field(L, "reason", reason);
	return 1;
}

void PushChange(lua_State *L, std::string_view source, std::string_view candidate) {
	size_t start = 0;
	while (!source.empty() && !candidate.empty() && source.front() == candidate.front()) {
		source.remove_prefix(1);
		candidate.remove_prefix(1);
		++start;
	}
	while (!source.empty() && !candidate.empty() && source.back() == candidate.back()) {
		source.remove_suffix(1);
		candidate.remove_suffix(1);
	}
	Span(L, {.start = start, .length = source.size()});
	Push(L, candidate);
	lua_setfield(L, -2, "replacement");
}
}

int AssPreview(lua_State *L, AssFile& file) {
	auto const batch = PlanPreview(L, file);
	Push(L, batch.Text(0));
	return 1;
}

int AssCheck(lua_State *L, AssFile *file) {
	if (file == nullptr) {
		return Denied(L, "read_only");
	}
	int const last = lua_gettop(L);
	try {
		auto const batch = PlanPreview(L, *file);
		auto const& source = file->Events.front().Text.get();
		auto const& candidate = batch.Text(0);
		lua_createtable(L, 0, 7);
		set_field(L, "allowed", true);
		set_field(L, "evidence", "model");
		Push(L, source);
		lua_setfield(L, -2, "source");
		Push(L, candidate);
		lua_setfield(L, -2, "candidate");
		set_field(L, "changed", source != candidate);
		lua_createtable(L, last - 5, 0);
		for (int i = 6; i <= last; ++i) {
			lua_pushvalue(L, i);
			lua_rawseti(L, -2, i - 5);
		}
		lua_setfield(L, -2, "models");
		if (source != candidate) {
			PushChange(L, source, candidate);
			lua_setfield(L, -2, "change");
		}
		return 1;
	}
	catch (TargetFailure const& failure) {
		Denied(L, failure.what());
		for (auto const& [target, model] : models) {
			if (target == failure.target) {
				Push(L, model);
				lua_setfield(L, -2, "target");
				break;
			}
		}
		if (failure.field != 0) {
			Push(L, FieldDefinition(failure.field).name);
			lua_setfield(L, -2, "field");
		}
		if (failure.original) {
			set_field(L, "original_value", *failure.original);
		}
		if (failure.candidate) {
			set_field(L, "candidate_value", *failure.candidate);
		}
		return 1;
	}
	catch (std::invalid_argument const& error) {
		return Denied(L, error.what());
	}
}

void PreloadAss(lua_State *L) {
	lua_getglobal(L, "package");
	lua_getfield(L, -1, "preload");
	set_field<Open>(L, "aegisub.ass");
	lua_pop(L, 2);
}
}
