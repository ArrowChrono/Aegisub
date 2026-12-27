#include "tag_definition.h"
#include "command_scan.h"

#include <libaegisub/util.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <stdexcept>

namespace aegisub::ass {
namespace {
using enum Shape;
using enum Scope;
using enum EmptyMeaning;
// The mutable dialogue adapter has its own argument types and optional slots.
// These signatures describe historical writeback, never authorization to edit.
namespace signature {
using enum VariableDataType;
using enum AssParameterClass;
constexpr EditorParameter integer[] = {{.type = INT}};
constexpr EditorParameter toggle[] = {{.type = BOOL}};
constexpr EditorParameter text[] = {{.type = TEXT}};
constexpr EditorParameter number[] = {{.type = FLOAT}};
constexpr EditorParameter horizontal[] = {{.type = FLOAT, .classification = ABSOLUTE_SIZE_X}};
constexpr EditorParameter vertical[] = {{.type = FLOAT, .classification = ABSOLUTE_SIZE_Y}};
constexpr EditorParameter verticalInt[] = {{.type = INT, .classification = ABSOLUTE_SIZE_Y}};
constexpr EditorParameter size[] = {{.type = FLOAT, .classification = ABSOLUTE_SIZE_XY}};
constexpr EditorParameter sizeInt[] = {{.type = INT, .classification = ABSOLUTE_SIZE_XY}};
constexpr EditorParameter scaleX[] = {{.type = FLOAT, .classification = RELATIVE_SIZE_X}};
constexpr EditorParameter scaleY[] = {{.type = FLOAT, .classification = RELATIVE_SIZE_Y}};
constexpr std::span<EditorParameter const> resetScale{};
constexpr EditorParameter color[] = {{.type = TEXT, .classification = COLOR}};
constexpr EditorParameter alpha[] = {{.type = TEXT, .classification = ALPHA}};
constexpr EditorParameter duration[] = {{.type = INT, .classification = KARAOKE}};
constexpr EditorParameter start[] = {{.type = INT, .classification = KARAOKE_START}};
constexpr EditorParameter clip[] = {
	{.type = INT, .classification = ABSOLUTE_POS_X}, {.type = INT, .classification = ABSOLUTE_POS_Y},
	{.type = INT, .classification = ABSOLUTE_POS_X}, {.type = INT, .classification = ABSOLUTE_POS_Y}};
constexpr EditorParameter vectorClip[] = {{.type = INT, .classification = NORMAL, .arity_mask = 0b0010}, {.type = TEXT, .classification = DRAWING}};
constexpr EditorParameter point[] = {{.type = FLOAT, .classification = ABSOLUTE_POS_X}, {.type = FLOAT, .classification = ABSOLUTE_POS_Y}};
constexpr EditorParameter time{.type = INT, .classification = RELATIVE_TIME_START};
constexpr EditorParameter motion[] = {point[0], point[1], point[0], point[1], time, time};
constexpr EditorParameter fade[] = {{.type = INT}, {.type = INT}, {.type = INT}, time, time, time, time};
constexpr EditorParameter simpleFade[] = {time, {.type = INT, .classification = RELATIVE_TIME_END}};
constexpr EditorParameter transform[] = {
	{.type = INT, .classification = RELATIVE_TIME_START, .arity_mask = TransformArguments::time_mask},
	{.type = INT, .classification = RELATIVE_TIME_START, .arity_mask = TransformArguments::time_mask},
	{.type = FLOAT, .classification = NORMAL, .arity_mask = TransformArguments::acceleration_mask},
	{.type = BLOCK}};
}

constexpr TagDefinition definitions[] = {
	{.name = "blur", .shape = Decimal, .scope = Run, .writes = field::Blur, .parameters = "0..", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Nonnegative, .editor = signature::size},
	{.name = "bord", .shape = Decimal, .scope = Run, .writes = field::Border, .parameters = "0..", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Nonnegative, .editor = signature::vertical},
	{.name = "alpha", .shape = Alpha, .scope = Run, .writes = field::Alpha, .parameters = "&HAA&", .unit = "byte", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Alpha, .editor = signature::alpha},
	{.name = "xbord", .shape = Scalar, .scope = Run, .writes = field::BorderX, .parameters = "0..", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Nonnegative, .editor = signature::horizontal},
	{.name = "ybord", .shape = Scalar, .scope = Run, .writes = field::BorderY, .parameters = "0..", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Nonnegative, .editor = signature::vertical},
	{.name = "1a", .shape = Scalar, .scope = Run, .writes = field::Alpha1, .parameters = "&HAA&", .unit = "byte", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Alpha, .editor = signature::alpha},
	{.name = "2a", .shape = Scalar, .scope = Run, .writes = field::Alpha2, .parameters = "&HAA&", .unit = "byte", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Alpha, .editor = signature::alpha},
	{.name = "3a", .shape = Scalar, .scope = Run, .writes = field::Alpha3, .parameters = "&HAA&", .unit = "byte", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Alpha, .editor = signature::alpha},
	{.name = "4a", .shape = Scalar, .scope = Run, .writes = field::Alpha4, .parameters = "&HAA&", .unit = "byte", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Alpha, .editor = signature::alpha},
	{.name = "c", .shape = Scalar, .scope = Run, .writes = field::Color1, .parameters = "&HBBGGRR&", .unit = "bgr", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::color},
	{.name = "1c", .shape = Scalar, .scope = Run, .writes = field::Color1, .parameters = "&HBBGGRR&", .unit = "bgr", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::color},
	{.name = "2c", .shape = Scalar, .scope = Run, .writes = field::Color2, .parameters = "&HBBGGRR&", .unit = "bgr", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::color},
	{.name = "3c", .shape = Scalar, .scope = Run, .writes = field::Color3, .parameters = "&HBBGGRR&", .unit = "bgr", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::color},
	{.name = "4c", .shape = Scalar, .scope = Run, .writes = field::Color4, .parameters = "&HBBGGRR&", .unit = "bgr", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::color},
	{.name = "r", .shape = String, .scope = Run, .writes = field::Style, .parameters = "[style]", .unit = "name", .empty = Reset, .transform = TransformMode::Unsupported, .editor = signature::text},
	{.name = "fs", .shape = Scalar, .scope = Run, .writes = field::Size, .parameters = "size | ±delta", .unit = "script", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::vertical},
	{.name = "fn", .shape = String, .scope = Run, .writes = field::Font, .parameters = "family", .unit = "name", .empty = Reset, .transform = TransformMode::Immediate, .editor = signature::text},
	{.name = "fe", .shape = Scalar, .scope = Run, .writes = field::Encoding, .parameters = "charset", .unit = "id", .empty = Reset, .transform = TransformMode::Immediate, .editor = signature::text},
	{.name = "b", .shape = Scalar, .scope = Run, .writes = field::Weight, .parameters = "0|1|100..900", .unit = "weight", .empty = Reset, .transform = TransformMode::Weight, .editor = signature::integer},
	{.name = "i", .shape = Scalar, .scope = Run, .writes = field::Italic, .parameters = "0|1", .unit = "bool", .empty = Reset, .transform = TransformMode::Immediate, .editor = signature::toggle},
	{.name = "u", .shape = Scalar, .scope = Run, .writes = field::Underline, .parameters = "0|1", .unit = "bool", .empty = Reset, .transform = TransformMode::Immediate, .editor = signature::toggle},
	{.name = "s", .shape = Scalar, .scope = Run, .writes = field::Strike, .parameters = "0|1", .unit = "bool", .empty = Reset, .transform = TransformMode::Immediate, .editor = signature::toggle},
	{.name = "be", .shape = Scalar, .scope = Run, .writes = field::Edge, .parameters = "0..", .unit = "count", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::sizeInt},
	{.name = "lua", .shape = Function, .scope = Run, .writes = field::All, .parameters = "(function,...)", .unit = "", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "1img", .shape = Function, .scope = Run, .writes = field::Image1 << 0, .parameters = "(file[,x,y])", .unit = "px", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "2img", .shape = Function, .scope = Run, .writes = field::Image1 << 1, .parameters = "(file[,x,y])", .unit = "px", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "3img", .shape = Function, .scope = Run, .writes = field::Image1 << 2, .parameters = "(file[,x,y])", .unit = "px", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "4img", .shape = Function, .scope = Run, .writes = field::Image1 << 3, .parameters = "(file[,x,y])", .unit = "px", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "1vc", .shape = Function, .scope = Run, .writes = field::GradientColor1 << 0, .parameters = "(corner1,corner2,corner3,corner4)", .unit = "bgr", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "2vc", .shape = Function, .scope = Run, .writes = field::GradientColor1 << 1, .parameters = "(corner1,corner2,corner3,corner4)", .unit = "bgr", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "3vc", .shape = Function, .scope = Run, .writes = field::GradientColor1 << 2, .parameters = "(corner1,corner2,corner3,corner4)", .unit = "bgr", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "4vc", .shape = Function, .scope = Run, .writes = field::GradientColor1 << 3, .parameters = "(corner1,corner2,corner3,corner4)", .unit = "bgr", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "1va", .shape = Function, .scope = Run, .writes = field::GradientAlpha1 << 0, .parameters = "(corner1,corner2,corner3,corner4)", .unit = "byte", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "2va", .shape = Function, .scope = Run, .writes = field::GradientAlpha1 << 1, .parameters = "(corner1,corner2,corner3,corner4)", .unit = "byte", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "3va", .shape = Function, .scope = Run, .writes = field::GradientAlpha1 << 2, .parameters = "(corner1,corner2,corner3,corner4)", .unit = "byte", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "4va", .shape = Function, .scope = Run, .writes = field::GradientAlpha1 << 3, .parameters = "(corner1,corner2,corner3,corner4)", .unit = "byte", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "jitter", .shape = Function, .scope = Run, .writes = field::Jitter, .parameters = "(left,right,up,down[,period[,seed]])", .unit = "px", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "distort", .shape = Function, .scope = Run, .writes = field::Distort, .parameters = "(x1,y1,x2,y2,x3,y3)", .unit = "ratio", .empty = Required, .transform = TransformMode::Interpolate},
	{.name = "blend", .shape = String, .scope = Run, .writes = field::Blend, .parameters = "over|add|sub|mult|scr|diff|rsub|isub|0..8", .unit = "mode", .empty = Reset, .transform = TransformMode::Immediate},
	{.name = "rnd", .shape = Scalar, .scope = Run, .writes = field::RandomAxes, .parameters = "strength", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "rndx", .shape = Scalar, .scope = Run, .writes = field::RandomX, .parameters = "strength", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "rndy", .shape = Scalar, .scope = Run, .writes = field::RandomY, .parameters = "strength", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "rndz", .shape = Scalar, .scope = Run, .writes = field::RandomZ, .parameters = "strength", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "rnds", .shape = Scalar, .scope = Run, .writes = field::RandomSeed, .parameters = "hex", .unit = "seed", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "xblur", .shape = Scalar, .scope = Run, .writes = field::BlurX, .parameters = "0..", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "yblur", .shape = Scalar, .scope = Run, .writes = field::BlurY, .parameters = "0..", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "fshp", .shape = Scalar, .scope = Run, .writes = field::ShiftX, .parameters = "offset", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "fsvp", .shape = Scalar, .scope = Run, .writes = field::ShiftY, .parameters = "offset", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "frs", .shape = Scalar, .scope = Run, .writes = field::Orientation, .parameters = "angle", .unit = "deg", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "z", .shape = Scalar, .scope = Run, .writes = field::Depth, .parameters = "depth", .unit = "script", .empty = Reset, .transform = TransformMode::Interpolate},
	{.name = "ortho", .shape = Scalar, .scope = Run, .writes = field::Orthogonal, .parameters = "0|1", .unit = "bool", .empty = Reset, .transform = TransformMode::Immediate},
	{.name = "fsp", .shape = Scalar, .scope = Run, .writes = field::Spacing, .parameters = "spacing", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::vertical},
	{.name = "fscx", .shape = Scalar, .scope = Run, .writes = field::ScaleX, .parameters = "scale", .unit = "%", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::scaleX},
	{.name = "fscy", .shape = Scalar, .scope = Run, .writes = field::ScaleY, .parameters = "scale", .unit = "%", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::scaleY},
	{.name = "fsc", .shape = Scalar, .scope = Run, .writes = field::Scale, .parameters = "[scale]", .unit = "%", .empty = Reset, .transform = TransformMode::Interpolate, .editor = signature::resetScale},
	{.name = "frx", .shape = Scalar, .scope = Run, .writes = field::RotateX, .parameters = "angle", .unit = "deg", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::number},
	{.name = "fry", .shape = Scalar, .scope = Run, .writes = field::RotateY, .parameters = "angle", .unit = "deg", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::number},
	{.name = "frz", .shape = Scalar, .scope = Run, .writes = field::RotateZ, .parameters = "angle", .unit = "deg", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::number},
	{.name = "fr", .shape = Scalar, .scope = Run, .writes = field::RotateZ, .parameters = "angle", .unit = "deg", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::number},
	{.name = "fax", .shape = Scalar, .scope = Run, .writes = field::ShearX, .parameters = "factor", .unit = "ratio", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::number},
	{.name = "fay", .shape = Scalar, .scope = Run, .writes = field::ShearY, .parameters = "factor", .unit = "ratio", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::number},
	{.name = "shad", .shape = Scalar, .scope = Run, .writes = field::Shadow, .parameters = "0..", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Nonnegative, .editor = signature::vertical},
	{.name = "xshad", .shape = Scalar, .scope = Run, .writes = field::ShadowX, .parameters = "offset", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::horizontal},
	{.name = "yshad", .shape = Scalar, .scope = Run, .writes = field::ShadowY, .parameters = "offset", .unit = "px", .empty = Reset, .transform = TransformMode::Interpolate, .scalar = ScalarType::Signed, .editor = signature::vertical},
	{.name = "k", .shape = Scalar, .scope = Cursor, .writes = field::Karaoke, .parameters = "duration", .unit = "cs", .empty = Required, .transform = TransformMode::Unsupported, .editor = signature::duration},
	{.name = "K", .shape = Scalar, .scope = Cursor, .writes = field::Karaoke, .parameters = "duration", .unit = "cs", .empty = Required, .transform = TransformMode::Unsupported, .editor = signature::duration},
	{.name = "kf", .shape = Scalar, .scope = Cursor, .writes = field::Karaoke, .parameters = "duration", .unit = "cs", .empty = Required, .transform = TransformMode::Unsupported, .editor = signature::duration},
	{.name = "ko", .shape = Scalar, .scope = Cursor, .writes = field::Karaoke, .parameters = "duration", .unit = "cs", .empty = Required, .transform = TransformMode::Unsupported, .editor = signature::duration},
	{.name = "kt", .shape = Scalar, .scope = Cursor, .writes = field::Karaoke, .parameters = "start", .unit = "cs", .empty = Reset, .transform = TransformMode::Unsupported, .editor = signature::start},
	{.name = "p", .shape = Scalar, .scope = Cursor, .writes = field::Drawing, .parameters = "0..", .unit = "level", .empty = Reset, .transform = TransformMode::Immediate, .editor = signature::integer},
	{.name = "pbo", .shape = Scalar, .scope = Cursor, .writes = field::Baseline, .parameters = "offset", .unit = "px", .empty = Reset, .transform = TransformMode::Immediate, .editor = signature::verticalInt},
	{.name = "q", .shape = Scalar, .scope = Cursor, .writes = field::Wrap, .parameters = "0..3", .unit = "mode", .empty = Reset, .transform = TransformMode::Immediate, .editor = signature::integer},
	{.name = "t", .shape = Transform, .scope = Run, .writes = 0, .parameters = "([t1,t2,][accel,]tags)", .unit = "ms", .empty = Required, .transform = TransformMode::Nested, .editor = signature::transform},
	{.name = "clip", .shape = Function, .scope = Line, .writes = field::Clip, .parameters = "(x1,y1,x2,y2) | ([scale,]path)", .unit = "script", .empty = Required, .transform = TransformMode::Interpolate, .editor = signature::clip},
	{.name = "iclip", .shape = Function, .scope = Line, .writes = field::Clip, .parameters = "(x1,y1,x2,y2) | ([scale,]path)", .unit = "script", .empty = Required, .transform = TransformMode::Interpolate, .editor = signature::clip},
	{.name = "pos", .shape = Function, .scope = Line, .writes = field::Position, .parameters = "(x,y[,z])", .unit = "script", .empty = Required, .transform = TransformMode::Immediate, .editor = signature::point},
	{.name = "move", .shape = Function, .scope = Line, .writes = field::Position, .parameters = "(x1,y1,x2,y2[,t1,t2])", .unit = "script", .empty = Required, .transform = TransformMode::Immediate, .motion_arguments = 4, .editor = signature::motion},
	{.name = "moves3", .shape = Function, .scope = Line, .writes = field::Position, .parameters = "(x1,y1,x2,y2,x3,y3[,t1,t2])", .unit = "script", .empty = Required, .transform = TransformMode::Unsupported, .motion_arguments = 6},
	{.name = "moves4", .shape = Function, .scope = Line, .writes = field::Position, .parameters = "(x1,y1,x2,y2,x3,y3,x4,y4[,t1,t2])", .unit = "script", .empty = Required, .transform = TransformMode::Unsupported, .motion_arguments = 8},
	{.name = "mover", .shape = Function, .scope = Line, .writes = field::Position, .parameters = "(x1,y1,x2,y2,a1,a2,r1,r2[,t1,t2])", .unit = "script", .empty = Required, .transform = TransformMode::Unsupported, .motion_arguments = 8},
	{.name = "movevc", .shape = Function, .scope = Line, .writes = field::Clip, .parameters = "(x1,y1[,x2,y2[,t1,t2]])", .unit = "script", .empty = Required, .transform = TransformMode::Unsupported},
	{.name = "org", .shape = Function, .scope = Line, .writes = field::Origin, .parameters = "(x,y) | Mod: (x1,y1,x2,y2[,t1,t2])", .unit = "script", .empty = Required, .transform = TransformMode::Immediate, .editor = signature::point},
	{.name = "an", .shape = Scalar, .scope = Line, .writes = field::Alignment, .parameters = "1..9", .unit = "keypad", .empty = Required, .transform = TransformMode::Immediate, .scalar = ScalarType::Alignment, .editor = signature::integer},
	{.name = "a", .shape = Scalar, .scope = Line, .writes = field::Alignment, .parameters = "1..3|5..7|9..11", .unit = "ssa", .empty = Required, .transform = TransformMode::Immediate, .editor = signature::integer},
	{.name = "fade", .shape = Function, .scope = Line, .writes = field::Fade, .parameters = "(a1,a2,a3,t1,t2,t3,t4)", .unit = "ms", .empty = Required, .transform = TransformMode::Unsupported, .editor = signature::fade},
	{.name = "fad", .shape = Function, .scope = Line, .writes = field::Fade, .parameters = "(in,out)", .unit = "ms", .empty = Required, .transform = TransformMode::Unsupported, .editor = signature::simpleFade},
};
// Keep the public order and definition addresses stable. Recognition uses
// declaration priority, even where a longer spelling shares a prefix.
constexpr auto by_name = [] {
	std::array<TagDefinition const *, std::size(definitions)> index{};
	for (size_t i = 0; i < index.size(); ++i) index[i] = &definitions[i];
	std::ranges::sort(index, {}, &TagDefinition::name);
	return index;
}();
constexpr auto aggregate = [](TagDefinition const& def) { return !std::has_single_bit(def.writes); };
constexpr auto by_field = [] {
	struct Index {
		std::array<TagDefinition const *, 64> single{};
		std::array<TagDefinition const *, std::ranges::count_if(definitions, aggregate)> masks{};
	} index;
	size_t count = 0;
	for (auto const& def : definitions) {
		if (aggregate(def)) index.masks[count++] = &def;
		else {
			auto& first = index.single[std::countr_zero(def.writes)];
			if (!first) first = &def;
		}
	}
	std::ranges::sort(index.masks, [](auto a, auto b) {
		return a->writes == b->writes ? a < b : a->writes < b->writes;
	});
	return index;
}();
auto PrefixCandidates(std::string_view command) {
	return std::ranges::equal_range(by_name, command.empty() ? '\0' : command.front(), {},
		[](TagDefinition const *def) { return def->name.front(); });
}
bool Letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
}

std::string_view Issue::Category() const {
	if (code == "command_padding" || code == "ambiguous_name" || code == "transform_scope_divergence" || code == "noncanonical_drawing_mode") {
		return "compatibility";
	}
	if (code == "occupied_position" || code == "occupied_alignment" || code == "occupied_line_property") return "order";
	if (code == "missing_target" || code == "missing_time" || code == "missing_resolution" || code == "incomplete_style_table" ||
		code.starts_with("unsupported_") || code.starts_with("unknown_")) {
		return "context";
	}
	if (code == "invalid_number" || code == "number_out_of_range" || code == "trailing_characters" || code == "invalid_alpha" ||
		code == "invalid_alignment" || code == "invalid_coordinate" || code == "missing_coordinates") return "value";
	return "structure";
}

std::string_view Issue::Severity() const {
	if (code == "missing_close_brace" || code == "missing_close_paren" || code == "missing_tag_name") return "incomplete";
	auto category = Category();
	if (category == "context") return "info";
	if (category == "compatibility" || category == "order") return "warning";
	return "error";
}

std::span<TagDefinition const> Definitions() { return definitions; }

TagDefinition const *FindFieldDefinition(Fields field) {
	if (std::has_single_bit(field)) {
		return by_field.single[std::countr_zero(field)];
	}
	else {
		// Preserve lookups of aggregate masks such as bord and alpha.
		auto it = std::ranges::lower_bound(by_field.masks, field, {}, &TagDefinition::writes);
		if (it != by_field.masks.end() && (*it)->writes == field) return *it;
	}
	return nullptr;
}
TagDefinition const& FieldDefinition(Fields field) {
	if (auto def = FindFieldDefinition(field)) return *def;
	throw std::invalid_argument("unknown_field");
}

TagDefinition const *Lookup(std::string_view name) {
	auto it = std::ranges::lower_bound(by_name, name, {}, &TagDefinition::name);
	return it != by_name.end() && (*it)->name == name ? *it : nullptr;
}

TagDefinition const *RecognizeEditorPrefix(std::string_view command) {
	TagDefinition const *best = nullptr;
	for (auto def : PrefixCandidates(command)) {
		if (def->editor && (!best || def->name.size() > best->name.size()) && command.starts_with(def->name)) {
			best = def;
		}
	}
	return best;
}

std::span<EditorParameter const> TagDefinition::EditorParameters(size_t slots) const {
	if (writes == field::Fade) {
		if (slots == 2) {
			return signature::simpleFade;
		}
		if (slots == 7) {
			return signature::fade;
		}
		return {};
	}
	if (editor && writes == field::Clip && slots != 4) {
		return signature::vectorClip;
	}
	return editor.value();
}

Recognition Recognize(std::string_view command) {
	size_t length = 0;
	for (char c : command) {
		if (!Letter(c) && !(c >= '0' && c <= '9') && c != '_') break;
		++length;
	}
	auto candidate = command.substr(0, length);
	if (candidate.starts_with("rnd") || candidate.starts_with("moves3") || candidate == "moves4" || candidate == "mover" || candidate == "movevc" || HasNumericScaleSuffix(candidate)) {
		return {.name = candidate, .ambiguous = true};
	}
	TagDefinition const *first = nullptr;
	for (auto def : PrefixCandidates(command)) {
		if (!command.starts_with(def->name)) continue;
		auto suffix = command.substr(def->name.size());
		if (!def->AcceptsLetterSuffix() && !suffix.empty() && Letter(suffix.front())) continue;
		if (!first || def < first) first = def;
	}
	if (first) return {.name = command.substr(0, first->name.size())};
	return {.name = candidate};
}

bool NameIs(std::string_view name, std::string_view token) {
	return name.starts_with(token) && (name.size() == token.size() || !Letter(name[token.size()]));
}

namespace {
std::optional<double> ReadFiniteNumber(std::string_view text, std::chars_format format) {
	auto begin = text.find_first_not_of(" \t");
	if (begin == std::string_view::npos) return {};
	auto end = text.find_last_not_of(" \t") + 1;
	if (text[begin] == '+') {
		++begin;
		if (begin == end || text[begin] == '-') return {};
	}
	double value = 0;
	auto parsed = agi::util::try_parse(text.data() + begin, text.data() + end, value, format);
	if (parsed.ec != std::errc{} || parsed.ptr != text.data() + end || !std::isfinite(value)) return {};
	return value;
}

std::optional<int> SignedDecimal(std::string_view raw, bool require_end) {
	if (raw.starts_with('+')) {
		raw.remove_prefix(1);
		if (raw.starts_with('-')) {
			return {};
		}
	}
	if (raw.empty()) {
		return {};
	}
	int value = 0;
	auto const *end = raw.data() + raw.size();
	auto const parsed = std::from_chars(raw.data(), end, value);
	if (parsed.ec != std::errc{} || (require_end && parsed.ptr != end)) {
		return {};
	}
	return value;
}
}

std::optional<double> ParseTagDecimal(std::string_view text) {
	return ReadFiniteNumber(text, std::chars_format::fixed);
}

std::optional<double> ParseTagNumber(std::string_view text) {
	return ReadFiniteNumber(text, std::chars_format::general);
}

std::optional<int> ParseTagInteger(std::string_view raw) {
	return SignedDecimal(raw, true);
}

std::optional<int> ParseTagIntegerPrefix(std::string_view raw) {
	return SignedDecimal(raw.substr(CommandPadding(raw)), false);
}

std::optional<int> ParseVectorClipScale(std::string_view raw) {
	auto const scale = ParseTagInteger(raw);
	if (!scale || *scale < 1 || *scale > 31) {
		return {};
	}
	return scale;
}

Value ParseValue(std::string_view name, std::string_view raw) {
	auto def = Lookup(name);
	if (def == nullptr || !def->Writable()) {
		return {};
	}
	auto start = raw.find_first_not_of(" \t");
	if (start == raw.npos) return {.status = ValueStatus::Empty};
	auto text = raw.substr(start, raw.find_last_not_of(" \t") + 1 - start);
	auto invalid = [&](std::string_view code, size_t offset = 0) -> Value {
		return {.status = ValueStatus::Invalid, .number = {}, .digits = {}, .issue = Issue{.code = code, .span = {.start = start + offset, .length = text.size() - offset}}};
	};
	if (def->scalar == ScalarType::Alignment) {
		auto value = ParseTagInteger(text);
		if (!value || *value < 1 || *value > 9) return invalid("invalid_number");
		return {.status = ValueStatus::Valid, .number = static_cast<double>(*value), .digits = {.start = start, .length = text.size()}};
	}
	if (def->scalar == ScalarType::Alpha) {
		if (text.size() != 5 || !(text.starts_with("&H") || text.starts_with("&h")) || text.back() != '&') return invalid("invalid_alpha");
		unsigned byte = 0;
		auto result = std::from_chars(text.data() + 2, text.data() + 4, byte, 16);
		if (result.ec != std::errc{} || result.ptr != text.data() + 4) return invalid("invalid_alpha");
		return {.status = ValueStatus::Valid, .number = static_cast<double>(byte), .digits = {.start = start + 2, .length = 2}};
	}
	auto token = text;
	bool negative = def->scalar == ScalarType::Signed && token.starts_with('-');
	if (negative || token.starts_with('+')) token.remove_prefix(1);
	if (token.empty() || (token.front() != '.' && (token.front() < '0' || token.front() > '9'))) return invalid("invalid_number");
	double number = 0;
	auto end = token.data() + token.size();
	auto result = agi::util::try_parse(token.data(), end, number, std::chars_format::fixed);
	if (result.ec == std::errc::invalid_argument) return invalid("invalid_number");
	if (result.ec != std::errc{} || !std::isfinite(number)) return invalid("number_out_of_range");
	if (result.ptr != end) return invalid("trailing_characters", result.ptr - text.data());
	return {.status = ValueStatus::Valid, .number = negative ? -number : number, .digits = {.start = start, .length = text.size()}};
}

std::optional<double> ColorValue(std::string_view raw) {
	if (raw.size() != 9 || !(raw.starts_with("&H") || raw.starts_with("&h")) || raw.back() != '&') return {};
	unsigned value = 0;
	auto end = raw.data() + 8;
	auto parsed = std::from_chars(raw.data() + 2, end, value, 16);
	if (parsed.ec != std::errc{} || parsed.ptr != end) return {};
	return value;
}

std::optional<double> ReadOverrideChannel(std::string_view raw, bool color) {
	if (raw.starts_with("&h")) {
		return 0;
	}
	return color ? ColorValue(raw) : ParseValue("alpha", raw).number;
}

std::string FormatAbsolute(std::string_view name, double number) {
	auto def = Lookup(name);
	if (!def || !std::isfinite(number) || number < 0) throw std::invalid_argument("invalid_property");
	if (def->unit == "byte") {
		if (auto value = FormatValue("alpha", number)) return *value;
	}
	else if (def->unit == "bgr") {
		if (number > 0xffffff || number != std::trunc(number)) throw std::invalid_argument("invalid_color");
		std::string result = "&H000000&";
		auto bgr = static_cast<unsigned>(number);
		for (int i = 7; i >= 2; --i, bgr >>= 4) result[i] = "0123456789ABCDEF"[bgr & 15];
		return result;
	}
	else if (name == "b" || name == "i" || name == "u" || name == "s") {
		if (number == 0 || number == 1) return number == 1 ? "1" : "0";
	}
	else if (name == "blur" || name == "xbord" || name == "ybord" || name == "bord" ||
		name == "fs" || name == "fscx" || name == "fscy") {
		bool positive = def->writes & (field::Size | field::Scale);
		if (number <= (positive ? 1000 : 100) && (!positive || number >= 1)) return FormatValue("bord", number).value();
	}
	throw std::invalid_argument("unsupported_property_value");
}

std::optional<AlignmentCommand> ReadAlignment(std::string_view command) {
	// Renderer dispatch tests alpha before an and a, even for malformed names.
	if (!command.starts_with('a') || command.starts_with("alpha")) {
		return {};
	}
	auto name = command.substr(0, command.starts_with("an") ? 2 : 1);
	auto argument = command.substr(name.size());
	// The first close or the block boundary ends the list, even on damaged input.
	if (auto open = argument.find('('); open != argument.npos) {
		auto region = argument.substr(open + 1);
		argument = ScalarArgument(argument.substr(0, open), region.substr(0, region.find(')')));
	}
	return AlignmentCommand{.name = name, .argument = argument};
}

AlignmentValue AlignmentCommand::Resolve() const {
	bool const legacy = name == "a";
	int const value = ParseTagIntegerPrefix(argument).value_or(0);
	int const keypad = legacy ? NormalizeLegacyAssAlignment(value, 0) : (value >= 1 && value <= 9 ? value : 0);
	return {.keypad = keypad, .invalid = !keypad || (legacy && (value == 4 || value == 8))};
}

// Standard targets dispatch any r prefix as a reset, including Mod's rnd names.
// Trim command padding, but preserve spaces between the r and the style name.
std::optional<std::string_view> ResetArgument(std::string_view command) {
	auto begin = CommandPadding(command);
	if (begin == command.size() || command[begin] != 'r') {
		return {};
	}
	auto end = command.find_last_not_of(" \t");
	return command.substr(begin + 1, end - begin);
}

static std::string_view FontArgument(std::string_view raw) {
	auto const open = raw.find('(');
	auto suffix = raw.substr(0, open);
	auto const end = suffix.find_last_not_of(" \t");
	auto value = suffix.substr(0, end == std::string_view::npos ? 0 : end + 1);
	if (open != std::string_view::npos) {
		auto const region = raw.substr(open + 1);
		value = ScalarArgument(value, region.substr(0, region.find(')')));
	}
	return value;
}

std::string_view FontNumberArgument(std::string_view raw) {
	auto const value = FontArgument(raw);
	return value.substr(CommandPadding(value));
}

// The zero sentinel is tested before skipping leading whitespace. " 0" is a family name.
std::string_view FontFamilyArgument(std::string_view raw) {
	auto const value = FontArgument(raw);
	return value == "0" ? std::string_view{} : value.substr(CommandPadding(value));
}

bool IsFontReset(std::string_view argument) {
	return FontFamilyArgument(argument).empty();
}

AbsoluteValue ParseAbsolute(std::string_view name, std::string_view raw) {
	if (raw.empty() || raw.size() > 128 || raw.front() == ' ' || raw.back() == ' ' ||
		raw.find_first_of("{}\\\r\n\t,()") != raw.npos || raw.find('\0') != raw.npos)
		throw std::invalid_argument("invalid_argument");
	if (name == "fn") {
		if (IsFontReset(raw)) throw std::invalid_argument("invalid_family");
		return {.argument = std::string(raw)};
	}
	// Decimal rounding can turn a fractional prefix into a different switch.
	if (name == "b" || name == "i" || name == "u" || name == "s") {
		if (raw != "0" && raw != "1") throw std::invalid_argument("invalid_switch");
		return {.argument = std::string(raw), .number = raw == "1" ? 1. : 0.};
	}
	auto def = Lookup(name);
	if (!def || raw.front() == '+' || raw.front() == '-') throw std::invalid_argument("invalid_property");
	auto number = def->unit == "bgr" ? ColorValue(raw) : ParseValue(def->unit == "byte" ? "alpha" : "bord", raw).number;
	if (!number) throw std::invalid_argument("invalid_argument");
	return {.argument = FormatAbsolute(name, *number), .number = number};
}

bool TagDefinition::Constructible() const {
	return ReplaceableCompound() || Writable() || name == "fn" || name == "r" || name == "fs" || name == "fscx" || name == "fscy" ||
		   name == "b" || name == "i" || name == "u" || name == "s" || name == "q" || name == "be" || name == "p" || name == "pbo" ||
		   name == "org" || name == "fad" || name == "fade";
}

bool TagDefinition::ReplaceableCompound() const {
	return name == "clip" || name == "iclip" || name == "pos" || name == "move" || name == "t" ||
		   (shape == Shape::Scalar && unit == "bgr") || writes == field::Karaoke;
}

std::optional<std::string> FormatValue(std::string_view name, double number) {
	auto def = Lookup(name);
	if (!def || !def->Writable() || !std::isfinite(number) || (number < 0 && def->scalar != ScalarType::Signed)) {
		return {};
	}
	if (def->scalar == ScalarType::Alignment && (number < 1 || number > 9 || std::trunc(number) != number)) return {};
	if (def->scalar == ScalarType::Alpha) {
		if (number > 255 || std::trunc(number) != number) return {};
		constexpr std::string_view hex = "0123456789ABCDEF";
		auto byte = static_cast<unsigned>(number);
		return std::string{'&', 'H', hex[byte >> 4], hex[byte & 15], '&'};
	}
	if (number == 0) return "0";
	// Fixed shortest round trips include the leading zeros of binary64 subnormals.
	char buffer[384];
	auto result = std::to_chars(buffer, buffer + sizeof buffer, number, std::chars_format::fixed);
	if (result.ec != std::errc{}) throw std::length_error("decimal representation");
	return std::string(buffer, result.ptr);
}
}
