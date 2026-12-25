#include "semantics.h"
#include "font_geometry.h"
#include "karaoke.h"
#include "command_scan.h"
#include <libaegisub/ass/command.h>
#include <libaegisub/ass/text.h>
#include <libaegisub/ass/drawing.h>
#include <libaegisub/string_utils.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <numbers>
#include <ranges>
#include <stdexcept>

namespace aegisub::ass {
ValueState FontSwitchState(Target target, Fields key, double value) {
	// Negative encodings differ between xy and pinterf.
	if (key == field::Encoding) return target == Target::VSFilter && value < 0 ? ValueState::Ambiguous : ValueState::Known;
	if (key == field::Weight && value > 900) return ValueState::Unsupported;
	return IsSwitchValue(key, value) ? ValueState::Known : ValueState::Invalid;
}

Anchor SampleVSFilterPosition(Anchor start, Anchor end, double progress, double scale_x, double scale_y) {
	double const sx = 8. * scale_x;
	double const sy = 8. * scale_y;
	double x = std::trunc(start.x * sx);
	double y = std::trunc(start.y * sy);
	double const x2 = std::trunc(end.x * sx);
	double const y2 = std::trunc(end.y * sy);
	if (x != x2 || y != y2) {
		x = std::trunc(((1 - progress) * x) + (progress * x2));
		y = std::trunc(((1 - progress) * y) + (progress * y2));
	}
	return {.x = x / sx, .y = y / sy, .source = start.source};
}

namespace {
std::string DecodeText(std::string_view raw, Target target, int wrap_mode) {
	std::string text;
	text.reserve(raw.size());
	for (size_t i = 0; i < raw.size(); ++i) {
		auto c = raw[i];
		if (c == '\\' && i + 1 < raw.size()) {
			auto next = raw[i + 1];
			using agi::ass::TextEscape;
			auto escape = agi::ass::ClassifyTextEscape(next);
			if (escape == TextEscape::HardBreak || escape == TextEscape::SoftBreak) {
				c = agi::ass::IsLineBreak(escape, wrap_mode) ? '\n' : ' ';
			}
			else if (escape == TextEscape::HardSpace) {
				text += "\xc2\xa0";
				++i;
				continue;
			}
			else if (target == Target::Libass && (next == '{' || next == '}')) c = next;
			if (c != '\\') ++i;
		}
		if (target == Target::Libass && c == '\t') c = ' ';
		text += c;
	}
	return text;
}

// Integer readers stop at the decimal point. Converting the fraction first
// can carry into the next integer and change the equal-endpoint move branch.
enum class Fraction : std::uint8_t { Truncate, RequireZero };
std::optional<double> IntegerPart(std::string_view raw, Fraction fraction = Fraction::Truncate) {
	auto first = raw.find_first_not_of(" \t");
	if (first == raw.npos) return {};
	raw = raw.substr(first, raw.find_last_not_of(" \t") - first + 1);
	if (raw.starts_with('+')) {
		raw.remove_prefix(1);
		if (raw.starts_with('-')) return {};
	}
	int value = 0;
	auto end = raw.data() + raw.size();
	auto parsed = std::from_chars(raw.data(), end, value);
	if (parsed.ec != std::errc{}) return {};
	if (parsed.ptr != end) {
		if (*parsed.ptr != '.') return {};
		for (auto p = parsed.ptr + 1; p != end; ++p)
			if (*p < '0' || *p > '9' || (fraction == Fraction::RequireZero && *p != '0')) return {};
	}
	return value;
}
template<size_t N>
std::optional<std::array<double, N>> Coordinates(SyntaxTree const& tree, Operation const& op, bool allow_extra = false) {
	if (op.parameters.size() < N || (!allow_extra && op.parameters.size() != N)) return {};
	std::array<double, N> values;
	for (size_t i = 0; i < N; ++i) {
		auto value = ParseTagDecimal(tree.Slice(op.parameters[i]));
		if (!value) return {};
		values[i] = *value;
	}
	return values;
}
std::optional<int> ClipScale(SyntaxTree const& tree, Operation const& op) {
	if (op.parameters.size() == 1) return 1;
	if (op.parameters.size() != 2) return {};
	return ParseVectorClipScale(tree.Slice(op.parameters.front()));
}
bool CompleteClipPath(SyntaxTree const& tree, Operation const& op) {
	if (op.complete_clip_path) return *op.complete_clip_path;
	auto path = tree.Slice(op.parameters.back());
	using namespace agi::ass::drawing;
	// The highlighter flags partial coordinate groups, but no token exists
	// to flag when a command is missing its entire argument list.
	bool pending = false;
	bool coordinates = false;
	for (auto token : LexDrawing(path)) {
		if (token.type == LexemeType::Error) return false;
		if (token.type == LexemeType::Command) {
			for (char command : path.substr(0, token.length)) {
				if (pending) return false;
				pending = command != 'c';
			}
		}
		else if (token.type != LexemeType::Normal) {
			pending = false;
			coordinates = true;
		}
		path.remove_prefix(token.length);
	}
	return coordinates && !pending;
}
std::optional<double> Progress(SyntaxTree const& tree, Operation const& transform, Context const& context, ValueState& failure) {
	failure = ValueState::Invalid;
	auto const& slots = transform.parameters;
	TransformArguments const form{.count = slots.size()};
	if (!form.Valid() || transform.binding == Binding::Invalid) {
		return {};
	}
	auto parameter = [&](size_t i) { return ParseTagDecimal(tree.Slice(slots[i])); };
	// Supplying acceleration changes the timestamp reader even when it is 1.
	auto time = [&](size_t i) {
		if (!form.HasTimes()) {
			return std::optional<double>{0};
		}
		return form.HasAcceleration() ? IntegerPart(tree.Slice(slots[i])) : parameter(i);
	};
	auto start = time(0);
	auto end = time(1);
	auto acceleration = form.HasAcceleration() ? parameter(slots.size() - 2) : std::optional<double>{1};
	if (!start || !end || !acceleration || *acceleration <= 0) return {};
	auto const finish = TransformEnd(std::trunc(*end), context.duration_ms);
	if (!context.relative_ms || !finish) {
		failure = ValueState::MissingContext;
		return {};
	}
	return TransformProgress(*context.relative_ms, std::trunc(*start), *finish, *acceleration);
}

template <class A, class F>
void EachAttribute(A& a, Fields mask, F visit) {
	if (mask & field::Encoding) visit(a.encoding, field::Encoding);
	if (mask & field::Weight) visit(a.weight, field::Weight);
	if (mask & field::Italic) visit(a.italic, field::Italic);
	if (mask & field::Underline) visit(a.underline, field::Underline);
	if (mask & field::Strike) visit(a.strike, field::Strike);
	if (mask & field::Spacing) visit(a.spacing, field::Spacing);
	if (mask & field::RotateX) visit(a.angle_x, field::RotateX);
	if (mask & field::RotateY) visit(a.angle_y, field::RotateY);
	if (mask & field::RotateZ) visit(a.angle_z, field::RotateZ);
	if (mask & field::ShearX) visit(a.shear_x, field::ShearX);
	if (mask & field::ShearY) visit(a.shear_y, field::ShearY);
	if (mask & field::Edge) visit(a.edge, field::Edge);
	if (mask & field::ShadowX) visit(a.shadow_x, field::ShadowX);
	if (mask & field::ShadowY) visit(a.shadow_y, field::ShadowY);
	for (size_t i = 0; i < 4; ++i)
		if (mask & (field::Color1 << i)) visit(a.colors[i], field::Color1 << i);
}
template <class R, class F>
void EachProperty(R& run, Fields mask, F visit) {
	EachAttribute(run.attributes, mask, visit);
	if (mask & field::ModStyle) {
		auto key = field::ShiftX;
		for (auto& property : run.mod_style) {
			if (mask & key) visit(property, key);
			key <<= 1;
		}
	}
	if (mask & field::Font) visit(run.font, field::Font);
	if (mask & field::BorderX) visit(run.x, field::BorderX);
	if (mask & field::BorderY) visit(run.y, field::BorderY);
	if (mask & field::Size) visit(run.font_size, field::Size);
	if (mask & field::Blur) visit(run.blur, field::Blur);
	if (mask & field::ScaleX) visit(run.scale_x, field::ScaleX);
	if (mask & field::ScaleY) visit(run.scale_y, field::ScaleY);
	for (size_t i = 0; i < 4; ++i)
		if (mask & (field::Alpha1 << i)) visit(run.alpha[i], field::Alpha1 << i);
}
// libass ass_reset_render_context clears these channels even when the
// selected style is unknown. Blur and Z rotation can come from the style.
constexpr Fields libass_fixed_reset = field::RotateX | field::RotateY | field::ShearX | field::ShearY | field::Edge;
std::optional<double> DefaultValue(StyleValues const& style, Fields field) {
	if (field & field::Border) return style.border;
	if (field == field::Size) return style.size;
	if (field == field::ScaleX) return style.scale_x;
	if (field == field::ScaleY) return style.scale_y;
	if ((field & (field::Blur | libass_fixed_reset | field::ModStyle)) != 0) {
		return 0;
	}
	for (size_t i = 0; i < 4; ++i)
		if (field == (field::Alpha1 << i)) return style.alpha[i];
	std::optional<double> result;
	EachAttribute(style.attributes, field, [&](auto value, Fields) { result = value; });
	return result;
}
Property Value(std::optional<double> number, std::string_view reason, ValueState missing = ValueState::MissingContext) {
	return {.number = number, .reason = number ? reason : missing == ValueState::MissingContext ? "missing_style"
																								: reason,
			.state = number ? ValueState::Known : missing};
}
Property FromStyle(StyleValues const& style, Fields key, std::string_view reason) {
	if (key != field::Font) return Value(DefaultValue(style, key), reason);
	if (style.family.empty()) return {};
	return {.reason = reason, .state = ValueState::Known};
}
// VSFilter STS.cpp uses this historical palette, including comflowerblue
// and paleturqoise. Named black is distinct from numeric zero (white).
std::optional<unsigned> InlineColor(std::string_view raw) {
	static constexpr std::pair<std::string_view, unsigned> colors[] = {
		{"aliceblue", 0xf0f8ff}, {"antiquewhite", 0xfaebd7}, {"aqua", 0x00ff80}, {"aquamarine", 0x7fffd4},
		{"azure", 0xf0ffff}, {"beige", 0xf5f5dc}, {"bisque", 0xffe4c4}, {"black", 0x000000},
		{"blanchedalmond", 0xffedcd}, {"blue", 0x0000ff}, {"blueviolet", 0x8a2be2}, {"brown", 0xa52a2a},
		{"burlywood", 0xdeb887}, {"cadetblue", 0x5f9ea0}, {"chartreuse", 0x7fff00}, {"chocolate", 0xd2691e},
		{"comflowerblue", 0x6495ed}, {"coral", 0xff7f50}, {"cornsilk", 0xfff8dc}, {"crimson", 0xdc143c},
		{"cyan", 0x00ffff}, {"darkblue", 0x00008b}, {"darkcyan", 0x008b8b}, {"darkgoldenrod", 0xb8860b},
		{"darkgray", 0xa9a9a9}, {"darkgreen", 0x006400}, {"darkkhaki", 0xbdb76b}, {"darkolivegreen", 0x556b2f},
		{"darkorange", 0xff8c00}, {"darkorchid", 0x9932cc}, {"darkred", 0x8b0000}, {"darksalmon", 0xe9967a},
		{"darkseagreen", 0x8fbc8f}, {"darkslateblue", 0x483d8b}, {"darkslategray", 0x2f4f4f}, {"darkturquoise", 0x00ced1},
		{"darkviolet", 0x9400d3}, {"deeppink", 0xff1493}, {"deepskyblue", 0x00bfff}, {"dimgray", 0x696969},
		{"dodgerblue", 0x1e90ff}, {"firebrick", 0xb22222}, {"floralwhite", 0xfffaf0}, {"forestgreen", 0x228b22},
		{"fuchsia", 0xff00ee}, {"gainsboro", 0xdcdcdc}, {"ghostwhite", 0xf8f8ff}, {"gold", 0xffd700},
		{"goldenrod", 0xdaa520}, {"gray", 0x808080}, {"green", 0x008000}, {"greenyellow", 0xadff2f},
		{"honeydew", 0xf0fff0}, {"hotpink", 0xff69b4}, {"indianred", 0xcd5c5c}, {"ivory", 0xfffff0},
		{"khaki", 0xf0eb8c}, {"lavender", 0xe6e6fe}, {"lavenderblush", 0xfff0f5}, {"lawngreen", 0x7cfc00},
		{"lemonchiffon", 0xfffacd}, {"lightblue", 0xadd8ed}, {"lightcoral", 0xf08080}, {"lightcyan", 0xe0ffff},
		{"lightgoldenrodyellow", 0xfafad2}, {"lightgreen", 0x90ee90}, {"lightgrey", 0xd3d3d3}, {"lightpink", 0xffb6c1},
		{"lightsalmon", 0xffa07a}, {"lightseagreen", 0x20b2aa}, {"lightskyblue", 0x87cefa}, {"lightslategray", 0x778899},
		{"lightsteelblue", 0xb0c4de}, {"lightyellow", 0xffffe0}, {"lime", 0x00ff00}, {"limegreen", 0x32cd32},
		{"linen", 0xfaf0e6}, {"magenta", 0xff00ff}, {"maroon", 0x800000}, {"mediumaquamarine", 0x66cdaa},
		{"mediumblue", 0x0000cd}, {"mediumorchid", 0xba55d3}, {"mediumpurple", 0x9370db}, {"mediumseagreen", 0x3cb371},
		{"mediumslateblue", 0x7b68ee}, {"mediumspringgreen", 0x00fa9a}, {"mediumturquoise", 0x40e0dd}, {"mediumvioletred", 0xc71585},
		{"midnightblue", 0x191970}, {"mintcream", 0xf5fffa}, {"mistyrose", 0xffe4e1}, {"moccasin", 0xffe4b5},
		{"navajowhite", 0xffdead}, {"navy", 0x000080}, {"oldlace", 0xfdf5e6}, {"olive", 0x808000},
		{"olivedrab", 0x6b8e23}, {"orange", 0xffa500}, {"orangered", 0xff4500}, {"orchid", 0xda70d6},
		{"palegoldenrod", 0xeee8aa}, {"palegreen", 0x98fb98}, {"paleturqoise", 0xafeeee}, {"palevioletred", 0xdb7093},
		{"papayawhip", 0xffefd5}, {"peachpuff", 0xffdab9}, {"peru", 0xcd853f}, {"pink", 0xffc0cb},
		{"plum", 0xdda0dd}, {"powderblue", 0xb0e0e6}, {"purple", 0x9370db}, {"red", 0xff0000},
		{"rosybrown", 0xbc8f8f}, {"royalblue", 0x4169e1}, {"saddlebrown", 0x8b4513}, {"salmon", 0xfa8072},
		{"sandybrown", 0xf4a460}, {"seagreen", 0x2e8b57}, {"seashell", 0xfff5ee}, {"sienna", 0xa0522d},
		{"silver", 0xc0c0c0}, {"skyblue", 0x87ceeb}, {"slateblue", 0x6a5acd}, {"slategray", 0x708090},
		{"snow", 0xfffafa}, {"springgreen", 0x00ff7f}, {"steelblue", 0x4682b4}, {"tan", 0xd2b48c},
		{"teal", 0x008080}, {"thistle", 0xd8bfd8}, {"tomato", 0xff6347}, {"turquoise", 0x40e0d0},
		{"violet", 0xee82ee}, {"wheat", 0xf5deb3}, {"white", 0xffffff}, {"whitesmoke", 0xf5f5f5},
		{"yellow", 0xffff00}, {"yellowgreen", 0x9acd32},
	};
	while (raw.starts_with('#')) raw.remove_prefix(1);
	auto name = agi::util::strings::to_lower_copy(raw);
	auto it = std::ranges::lower_bound(colors, name, {}, &std::pair<std::string_view, unsigned>::first);
	unsigned rgb = 0;
	if (it != std::end(colors) && it->first == name) rgb = it->second;
	else {
		auto parsed = std::from_chars(raw.data(), raw.data() + raw.size(), rgb, 16);
		if (parsed.ec == std::errc::result_out_of_range) return {};
		if (!rgb) rgb = 0xffffff;
	}
	return ((rgb & 255) << 16) | (rgb & 0xff00) | ((rgb >> 16) & 255);
}
// The evaluation order matters before integer conversion. At 700/1000,
// the weighted sum from 1 to 11 is just below 8, while std::lerp gives 8.
double WeightedValue(double from, double to, double progress, Target target) {
	// Both VSFilter variants bypass interpolation for nearly equal inputs.
	if ((target == Target::VSFilter || target == Target::VSFilterMod) && std::abs(to - from) < 0.0001) return to;
	return (1 - progress) * from + progress * to;
}
// libass change_color and xy ParseSSATag truncate each masked component
// separately. Interpolating the packed integer would carry across bytes.
Property InterpolateChannels(double from, double to, double progress, bool color, Target target) {
	auto limit = color ? 0xffffffU : 0xffU;
	if (!(from >= 0 && from <= limit) || std::trunc(from) != from)
		return Value({}, "invalid_channel", ValueState::Invalid);
	unsigned mixed = 0;
	for (unsigned mask = 0xff; mask <= limit; mask <<= 8) {
		auto a = static_cast<unsigned>(from) & mask;
		auto b = static_cast<unsigned>(to) & mask;
		mixed |= static_cast<unsigned>(WeightedValue(a, b, progress, target)) & mask;
	}
	return Value(mixed, "transform");
}
bool EmptyHex(std::string_view raw) {
	return !raw.empty() && raw.find_first_not_of("&H") == raw.npos;
}

bool StaticTransformWrite(SyntaxTree const& tree, Operation const& op, Target target) {
	if (!op.transform || !op.definition || op.binding == Binding::Unsupported || target == Target::Unspecified) return false;
	auto name = op.definition->name;
	bool channel = (op.writes & field::Alpha) || (op.writes >= field::Color1 && op.writes <= field::Color4);
	if (channel && target != Target::Libass && EmptyHex(tree.Slice(op.argument))) return true;
	if (ImmediateScaleReset(op.writes, tree.Slice(op.argument), target) || op.definition->transform == TransformMode::Immediate || op.binding == Binding::Ignored) {
		return true;
	}
	return (channel || name == "bord" || name == "blur" || name == "fs" || (op.writes & field::ModStyle) != 0) &&
		tree.Slice(op.argument).find_first_not_of(" \t") == std::string_view::npos;
}

struct Evaluator {
	Evaluation result;
	Context const& context;
	SyntaxTree const& tree;
	Run run{};
	StyleValues current;
	std::optional<size_t> reset;
	std::optional<Property> reset_gap;
	std::vector<std::pair<Fields, Property>> rejected_geometry;
	void IssueAt(std::string_view code, size_t index, std::optional<size_t> related = {}) {
		Issue issue{.code = code, .span = tree.Tags()[index].span};
		if (related) issue.related = tree.Tags()[*related].span;
		result.issues.push_back(issue);
	}
	void WriteValue(Property& p, Fields key, Operation const& op, Property next, bool depends = false, bool fallback = false, std::string_view family = {}) {
		// Only libass reads subsequent empty arguments from the active reset.
		if (fallback && context.target == Target::Libass && reset_gap && next.state == ValueState::MissingContext && next.reason == "missing_style") {
			next = *reset_gap;
		}
		if (fallback || depends) {
			result.operations[op.node].reads |= key;
			for (auto parent = op.transform; parent; parent = result.operations[*parent].transform)
				result.operations[*parent].reads |= key;
		}
		next.script_dependent |= depends && p.script_dependent;
		next.source = op.node;
		if (result.mode == EvaluateMode::Full) {
			next.history = result.writes.size();
			result.writes.push_back({.field = key, .node = op.node, .before = {p, key == field::Font ? run.font.family : FontFamily{}},
				.value = next.number, .reads_previous = depends, .style_source = fallback && context.target == Target::Libass ? reset : std::nullopt,
				.state = next.state, .reason = next.reason});
		}
		if (key == field::Font && !(run.font.family == family)) run.font.family = FontFamily(family);
		p = next;
	}
	static constexpr Fields line_fields = field::Origin | field::Fade | field::Clip | field::Position | field::Alignment;
	void InvalidateLine(Fields fields, Property const& unknown) {
		result.uncertain_line |= fields;
		if ((fields & field::Origin) != 0) {
			result.origin.reset();
		}
		// A libass fade can still apply to runs preceding the damage.
		if ((fields & field::Fade) != 0 && context.target != Target::Libass) {
			result.fade.reset();
		}
		if ((fields & field::Clip) != 0) {
			result.vector_clip.reset();
			result.rectangle_clip = {};
		}
		if ((fields & field::Position) != 0) {
			result.position.reset();
		}
		if ((fields & field::Alignment) != 0) {
			result.alignment = unknown;
		}
	}
	void InvalidateRun(Fields fields, ValueState state, auto invalidate) {
		EachProperty(run, fields, invalidate);
		if ((fields & field::Drawing) != 0) {
			invalidate(run.cursor.drawing, field::Drawing);
		}
		if ((fields & field::Baseline) != 0) {
			invalidate(run.cursor.baseline, field::Baseline);
		}
		if ((fields & field::Wrap) != 0) {
			invalidate(run.cursor.wrap, field::Wrap);
		}
		if ((fields & field::Karaoke) != 0) {
			run.cursor.karaoke_state = state;
			run.cursor.karaoke_reason = "karaoke";
			run.cursor.karaoke_start.reset();
			run.cursor.karaoke_end.reset();
		}
		if ((fields & field::Style) == field::Style) {
			current = {};
			reset_gap.reset();
		}
	}
	void Invalidate(Operation const& op, ValueState state, std::string_view reason) {
		IssueAt(reason, op.node);
		auto unknown = Value({}, reason, state);
		unknown.script_dependent = reason == "unsupported_renderer_script";
		if (auto fields = op.writes & line_fields; fields != 0) {
			unknown.source = op.node;
			result.line_gaps.emplace_back(fields, unknown);
			InvalidateLine(fields, unknown);
		}
		InvalidateRun(op.writes, state, [&](Property& p, Fields key) { WriteValue(p, key, op, unknown, true); });
		if ((op.writes & field::Karaoke) != 0) {
			if (unknown.script_dependent) {
				run.cursor.karaoke_script_dependent = true;
				run.cursor.karaoke_reason = reason;
			}
			run.cursor.karaoke_source = op.node;
			if (!run.cursor.karaoke_first) {
				run.cursor.karaoke_first = op.node;
			}
		}
		if ((op.writes & field::Style) == field::Style) {
			reset = op.node;
		}
	}
	[[nodiscard]] bool HasStorageScale() const {
		return context.storage_width > 0 && context.storage_height > 0 && context.play_width > 0 && context.play_height > 0;
	}
	MotionSample SampleModMotion(Operation const& op) {
		auto count = op.parameters.size();
		auto known_size = HasStorageScale();
		if (!known_size && count == 6) return {.state = ValueState::MissingContext, .reason = "missing_resolution"};
		// Mod scales the time pair just like coordinates. Origins use eighths
		// of a pixel, vector offsets use whole pixels regardless of path scale.
		double grid = op.writes == field::Origin ? 8. : 1.;
		double sx = known_size ? grid * context.storage_width / context.play_width : 1.;
		double sy = known_size ? grid * context.storage_height / context.play_height : 1.;
		std::array<double, 6> values{};
		for (size_t i = 0; i < count; ++i) {
			auto number = ParseTagDecimal(tree.Slice(op.parameters[i]));
			if (!number) {
				IssueAt("invalid_coordinate", op.node);
				return {.state = ValueState::Invalid, .reason = "invalid_coordinate"};
			}
			values[i] = *number * (i % 2 == 0 ? sx : sy);
			if (known_size) values[i] = std::trunc(values[i]);
			if (values[i] < INT32_MIN || values[i] > INT32_MAX) {
				IssueAt("number_out_of_range", op.node);
				return {.state = ValueState::Invalid, .reason = "number_out_of_range"};
			}
		}
		double progress = 0;
		if (count > 2) {
			auto start = std::min(values[4], values[5]);
			auto end = std::max(values[4], values[5]);
			if (!context.relative_ms || (end <= 0 && !context.duration_ms)) {
				return {.state = ValueState::MissingContext, .reason = "missing_time"};
			}
			if (end <= 0) {
				start = 0;
				end = *context.duration_ms;
			}
			// Equal endpoints pin the offset even after the window.
			if (end > start) progress = std::clamp((*context.relative_ms - start) / (end - start), 0., 1.);
		}
		auto axis = [&](size_t i, double scale) {
			auto value = (1 - progress) * values[i] + progress * values[i + 2];
			return known_size ? std::trunc(value) / scale : value;
		};
		return {.point = Anchor{.x = axis(0, sx), .y = axis(1, sy), .source = op.node}};
	}
	void Place(Operation const& op) {
		if (result.uncertain_line & field::Position) return;
		if (op.binding == Binding::Invalid) {
			if (op.parameters.empty() && tree.Slice(tree.Tags()[op.node].argument) == "()")
				IssueAt("missing_coordinates", op.node);
			else if (!op.parameters.empty())
				IssueAt("invalid_arguments", op.node);
			else
				Invalidate(op, ValueState::Invalid, "unknown_position");
			return;
		}
		if (result.placement) {
			IssueAt("occupied_position", op.node, result.placement);
			return;
		}
		result.placement = op.node;
		if (op.writes & field::Depth) {
			// Mod stores X in the motion discriminator. The authored XY is not a reliable anchor.
			auto depth = ParseTagDecimal(tree.Slice(op.parameters[2]));
			EachProperty(run, field::Depth, [&](Property& p, Fields key) {
				WriteValue(p, key, op, depth ? Value(depth, "tag") : Value({}, "invalid_coordinate", ValueState::Invalid));
			});
			run.timed &= ~field::Depth;
			return;
		}

		auto coordinate = [&](size_t i) {
			auto raw = tree.Slice(op.parameters.at(i));
			if (auto number = ParseTagDecimal(raw)) return *number;
			IssueAt("invalid_coordinate", op.node);
			return ArgToDouble(raw);
		};
		auto placement = [&](double x, double y, double x2, double y2, double progress) {
			if (context.target != Target::VSFilter || !context.project_position)
				return Anchor{.x = std::lerp(x, x2, progress), .y = std::lerp(y, y2, progress), .source = op.node};
			return SampleVSFilterPosition({.x = x, .y = y, .source = op.node}, {.x = x2, .y = y2, .source = op.node}, progress,
				static_cast<double>(context.storage_width) / context.play_width,
				static_cast<double>(context.storage_height) / context.play_height);
		};
		if (context.project_position && !HasStorageScale()) {
			Invalidate(op, ValueState::MissingContext, "missing_resolution");
			return;
		}
		if (auto count = op.definition->motion_arguments) {
			if (!context.relative_ms) {
				IssueAt("missing_time", op.node);
				return;
			}
			double start = 0, end = 0;
			if (op.parameters.size() == count + 2u) {
				auto from = IntegerPart(tree.Slice(op.parameters[count]));
				auto to = IntegerPart(tree.Slice(op.parameters[count + 1]));
				if (!from || !to) {
					Invalidate(op, ValueState::Invalid, "invalid_time");
					return;
				}
				start = *from;
				end = *to;
			}
			auto const fraction = MotionProgress(*context.relative_ms, context.duration_ms, start, end);
			if (!fraction) {
				IssueAt("missing_time", op.node);
				return;
			}
			auto const progress = *fraction;
			auto x = coordinate(0), y = coordinate(1), x2 = coordinate(2), y2 = coordinate(3);
			auto mix = [progress](double a, double b) { return std::lerp(a, b, progress); };
			auto point = placement(x, y, x2, y2, progress);
			if (op.definition->name == "mover") {
				auto angle = mix(coordinate(4), coordinate(5)) * (std::numbers::pi / 180);
				// Mod scales the first radius horizontally and the last vertically.
				// Interpolate in storage space, then return the offset in script units.
				double sx = 1, sy = 1;
				if (HasStorageScale()) {
					sx = static_cast<double>(context.storage_width) / context.play_width;
					sy = static_cast<double>(context.storage_height) / context.play_height;
				}
				auto radius = mix(coordinate(6) * sx, coordinate(7) * sy);
				point.x += radius * std::cos(angle) / sx;
				point.y -= radius * std::sin(angle) / sy;
			}
			else if (count > 4 && (x != x2 || y != y2)) {
				// Mod pins both spline forms to the first point when the first pair coincides.
				auto axis = [&](double first, double second, size_t offset) {
					auto third = coordinate(4 + offset);
					auto left = mix(first, mix(second, third));
					if (count == 6) return left;
					auto right = mix(mix(second, third), mix(third, coordinate(6 + offset)));
					return mix(left, right);
				};
				point.x = axis(point.x, x2, 0);
				point.y = axis(point.y, y2, 1);
			}
			result.position = point;
		}
		else {
			auto x = coordinate(0);
			auto y = coordinate(1);
			result.position = placement(x, y, x, y, 0.);
		}
	}
	void Align(Operation const& op) {
		if (result.uncertain_line & field::Alignment) return;
		if (result.alignment.source) {
			IssueAt("occupied_alignment", op.node, *result.alignment.source);
			return;
		}
		auto const alignment = AlignmentCommand{.name = op.definition->name, .argument = tree.Slice(op.argument)}.Resolve();
		if (alignment.invalid) IssueAt("invalid_alignment", op.node);
		if (alignment.keypad) {
			WriteValue(result.alignment, field::Alignment, op, Value(alignment.keypad, "tag"));
		}
		else {
			WriteValue(result.alignment, field::Alignment, op, Value(Baseline().alignment, "style_fallback"), false, true);
		}
	}
	[[nodiscard]] StyleValues const& Baseline() const { return context.target == Target::Libass ? current : context.event; }
	void Reset(Operation const& op, std::string_view name) {
		reset = op.node;
		run.timed = 0;
		current = context.event;
		reset_gap.reset();
		std::string_view reason = "reset_style";
		if (!name.empty()) {
			if (context.unknown_styles.contains(name)) {
				reset_gap = Property{.reason = "unknown_reset", .state = ValueState::Ambiguous};
			}
			else if (auto style = context.styles.find(name); style != context.styles.end()) {
				current = style->second;
			}
			else if (!context.styles_complete) {
				reset_gap = Property{.reason = "incomplete_style_table"};
			}
			else {
				reason = "missing_reset_fallback";
			}
		}
		if (reset_gap) {
			current = {};
			IssueAt(reset_gap->reason, op.node);
		}
		EachProperty(run, field::Style | field::ModStyle, [&](Property& p, Fields key) {
			bool const fixed = context.target == Target::Libass && (key & libass_fixed_reset) != 0;
			WriteValue(p, key, op, reset_gap && !fixed ? *reset_gap : FromStyle(current, key, reason), false, false, current.family);
		});
	}
	[[nodiscard]] std::optional<double> SizeOrScale(std::string_view text) const {
		auto const number = ParseTagNumber(text);
		if (!number || context.target != Target::VSFilterMod) {
			return number;
		}
		// Mod reads the integer prefix of sizes and single-axis scales.
		text = text.substr(0, text.find_first_of("eE"));
		auto first = text.find_first_not_of(" \t+-");
		if (first != text.npos && text[first] == '.' && ParseTagDecimal(text)) return 0;
		return IntegerPart(text);
	}
	std::optional<double> ReadSizeOrSwitch(Operation const& op, std::string_view raw) {
		bool size = op.writes == field::Size;
		auto parse = [&](std::string_view text) -> std::optional<double> {
			if (size) return SizeOrScale(text);
			return IntegerPart(text, op.writes == field::Wrap ? Fraction::RequireZero : Fraction::Truncate);
		};
		auto strict = parse(raw);
		if (strict || raw.empty() || raw.find_first_of("()") != raw.npos) return strict;
		// A nonempty alphabetic suffix is ignored by the decimal reader.
		// Preserve invalid fractions and out-of-range integers as errors.
		auto suffix = raw.find_first_not_of(size ? " \t+-0123456789." : " \t+-0123456789");
		if (suffix == raw.npos || !((raw[suffix] >= 'a' && raw[suffix] <= 'z') || (raw[suffix] >= 'A' && raw[suffix] <= 'Z'))) return {};
		auto prefix = raw.substr(0, suffix);
		if (size && !prefix.empty() && (raw[suffix] == 'e' || raw[suffix] == 'E')) return {};
		auto value = suffix == raw.find_first_not_of(" \t") || (size && (prefix == "+" || prefix == "-")) ? std::optional<double>{0} : parse(prefix);
		if (value) IssueAt("invalid_scalar", op.node);
		return value;
	}
	void CursorTag(Operation const& op, std::string_view raw) {
		auto& c = run.cursor;
		auto name = op.definition->name;
		std::optional<double> n;
		if (op.writes == field::Karaoke) {
			// Mod reads whole centiseconds. The other renderers truncate each
			// syllable to milliseconds before advancing the event clock.
			if (tree.Slice(op.consumed).starts_with('<')) n = IntegerPart(raw).value_or(0) / 10.;
			else n = context.target == Target::VSFilterMod ? IntegerPart(raw) : ParseTagDecimal(raw);
			if (n && *n * 10 >= INT32_MIN && *n * 10 <= INT32_MAX)
				*n = std::trunc(*n * 10) / 10;
			else if (n) {
				Invalidate(op, ValueState::Unsupported, "karaoke_range");
				return;
			}
		}
		else if (name == "p") {
			n = agi::ass::DrawingLevel(raw);
		}
		else if (name == "q") n = ReadSizeOrSwitch(op, raw);
		else if (name == "pbo") n = context.target == Target::Libass ? ParseTagDecimal(raw) : IntegerPart(raw);
		else n = IntegerPart(raw, Fraction::RequireZero);
		if (raw.empty()) n = op.writes == field::Karaoke && name != "kt" ? 100 : 0;
		if (!n) {
			Invalidate(op, ValueState::Invalid, "invalid_number");
			return;
		}
		if (op.writes == field::Karaoke) {
			c.karaoke_source = op.node;
			if (!c.karaoke_first || name == "kt") c.karaoke_first = op.node;
		}
		if (name == "p")
			WriteValue(c.drawing, field::Drawing, op, Value(n, "drawing"));
		else if (name == "pbo")
			WriteValue(c.baseline, field::Baseline, op, Value(n, "baseline"));
		else if (name == "q") {
			auto const mode = static_cast<int>(*n);
			auto const value = raw.empty() || !agi::ass::IsWrapMode(mode) ? context.wrap : std::optional<int>{mode};
			WriteValue(c.wrap, field::Wrap, op, value ? Value(value, "wrap") : Property{.reason = "missing_wrap"});
		}
		else {
			bool absolute = name == "kt";
			if (!absolute && !c.karaoke_end) {
				return;
			}
			auto previous = static_cast<int>(std::round(c.karaoke_end.value_or(0) * 10));
			auto interval = AdvanceKaraoke(previous, std::llround(*n * 10), absolute);
			if (interval.end_ms < INT32_MIN || interval.end_ms > INT32_MAX) {
				Invalidate(op, ValueState::Unsupported, "karaoke_range");
				return;
			}
			c.karaoke_state = ValueState::Known;
			c.karaoke_script_dependent = false;
			c.karaoke_reason = "karaoke";
			c.karaoke_start = interval.start_ms / 10.;
			c.karaoke_end = interval.end_ms / 10.;
		}
	}
	void ApplyTexture(Operation const& op) {
		if (op.binding == Binding::Invalid) {
			Invalidate(op, ValueState::Invalid, "invalid_arguments");
			return;
		}
		auto key = op.definition->writes;
		auto index = std::countr_zero(key) - std::countr_zero(field::Image1);
		auto mask = (field::GradientColor1 | field::GradientAlpha1) << index;
		auto path = tree.Slice(op.parameters.front());
		auto resource = std::ranges::find_if(context.images, [&](auto const& item) { return item.first == path; });
		bool load = !op.transform && resource != context.images.end() && resource->second;
		if (!op.transform && (load || resource == context.images.end())) {
			EachProperty(run, mask, [&](Property& p, Fields field_key) {
				if (p.number == 0) return;
				result.operations[op.node].writes |= field_key;
				if (load) {
					run.timed &= ~field_key;
					WriteValue(p, field_key, op, Value(0, "texture"));
				}
				else WriteValue(p, field_key, op, {.reason = "missing_image_context"}, true);
			});
		}
		EachProperty(run, key, [&](Property& p, Fields field_key) {
			if (!op.transform && resource == context.images.end()) {
				WriteValue(p, field_key, op, {.reason = "missing_image_context"}, true);
				return;
			}
			Texture texture{.filename = op.parameters.front()};
			if (load) run.timed &= ~key;
			else {
				// A transform never loads a file. Even a failed load may move an earlier texture.
				if (op.parameters.size() < 3 || p.number != 1) return;
				texture = std::get<Texture>(result.samples.at({p.source.value(), key}));
			}
			if (op.parameters.size() >= 3) {
				ValueState failure = ValueState::Known;
				auto progress = op.transform ? Progress(tree, result.operations[*op.transform], context, failure) : std::optional<double>{1};
				if (op.transform) run.timed |= key;
				if (!progress) {
					WriteValue(p, field_key, op, {.reason = failure == ValueState::Invalid ? "invalid_time" : "missing_time", .state = failure}, true);
					return;
				}
				auto x = IntegerPart(tree.Slice(op.parameters[1]));
				auto y = IntegerPart(tree.Slice(op.parameters[2]));
				if (!x || !y) {
					WriteValue(p, field_key, op, Value({}, "invalid_coordinate", ValueState::Invalid), !load);
					return;
				}
				texture.x = static_cast<int>(WeightedValue(texture.x, *x, *progress, context.target));
				texture.y = static_cast<int>(WeightedValue(texture.y, *y, *progress, context.target));
			}
			result.samples.emplace(std::pair{op.node, key}, texture);
			WriteValue(p, field_key, op, Value(1, "texture"), !load);
		});
	}
	void ApplyGradient(Operation const& op) {
		if (op.binding == Binding::Invalid) {
			Invalidate(op, ValueState::Invalid, "invalid_arguments");
			return;
		}
		auto direct = op.definition->writes & field::Gradients;
		bool animated = op.transform && !StaticTransformWrite(tree, op, context.target);
		ValueState failure = ValueState::Known;
		auto progress = animated ? Progress(tree, result.operations[*op.transform], context, failure) : std::optional<double>{1};
		// Body and karaoke share the gradient drawing path, even with just one explicit channel.
		auto layer = direct ? (std::countr_zero(direct) - std::countr_zero(field::GradientColor1)) % 4 : -1;
		EachProperty(run, field::Images, [&](Property& p, Fields key) {
			if (p.number == 0) return;
			auto index = std::countr_zero(key) - std::countr_zero(field::Image1);
			if (direct ? (index != layer && (layer >= 2 || index >= 2)) : op.transform || !(op.definition->writes & (field::Color1 << index))) return;
			result.operations[op.node].writes |= key;
			run.timed &= ~key;
			WriteValue(p, key, op, Value(0, direct ? "gradient" : "solid_color"));
		});
		EachProperty(run, field::Gradients, [&](Property& p, Fields key) {
			bool color = key & field::GradientColors;
			auto index = (std::countr_zero(key) - std::countr_zero(field::GradientColor1)) % 4;
			auto base = (color ? field::Color1 : field::Alpha1) << index;
			bool inherit = direct && key != direct;
			if (direct) {
				if (index != layer && (layer >= 2 || index >= 2)) return;
				if (inherit && p.number != 0) return;
			}
			bool solid = !op.transform && (op.definition->writes & (field::Color1 << index));
			if (!direct && (p.number == 0 || (!solid && !(op.definition->writes & base)))) return;
			for (std::optional<size_t> node = op.node; node; node = result.operations[*node].transform)
				result.operations[*node].writes |= key;
			if (solid) {
				run.timed &= ~key;
				WriteValue(p, key, op, Value(0, "solid_color"));
				return;
			}
			bool depends = inherit || !progress || *progress < 1;
			if (animated || (inherit && (run.timed & base))) run.timed |= key;
			else run.timed &= ~key;
			Gradient value;
			if (depends) {
				if (p.number == 0) {
					p = run.At(base);
					if (p.number && *p.number >= 0 && *p.number <= (color ? 0xffffff : 0xff))
						value.corners.fill(static_cast<unsigned>(*p.number));
					else if (p.number) p = Value({}, "invalid_channel", ValueState::Invalid);
				}
				else if (p.number == 1) value = std::get<Gradient>(result.samples.at({p.source.value(), key}));
				if (p.state != ValueState::Known) {
					WriteValue(p, key, op, p, true);
					return;
				}
			}
			if (!inherit && !progress) {
				WriteValue(p, key, op, {.reason = failure == ValueState::Invalid ? "invalid_time" : "missing_time", .state = failure}, true);
				return;
			}
			if (!inherit) {
				for (size_t i = 0; i < value.corners.size(); ++i) {
					auto raw = tree.Slice(direct ? op.parameters[i] : op.argument);
					std::optional<double> number;
					if (direct) {
						number = color ? ColorValue(raw) : ParseValue("alpha", raw).number;
					}
					else {
						number = ReadOverrideChannel(raw, color);
					}
					if (!direct && (raw.empty() || EmptyHex(raw))) number = DefaultValue(Baseline(), base);
					if (!number || !(*number >= 0 && *number <= (color ? 0xffffff : 0xff))) {
						WriteValue(p, key, op, Value({}, "invalid_corner", ValueState::Invalid), depends);
						return;
					}
					auto target = static_cast<unsigned>(*number);
					// Mod stores RGB internally but skips reversal for an animated ordinary color.
					if (!direct && color && !raw.empty() && !EmptyHex(raw)) target = (target >> 16) | (target & 0xff00) | ((target & 0xff) << 16);
					auto mixed = InterpolateChannels(value.corners[i], target, *progress, color, context.target);
					value.corners[i] = static_cast<unsigned>(mixed.number.value());
				}
			}
			result.samples.emplace(std::pair{op.node, key}, value);
			WriteValue(p, key, op, Value(1, inherit ? "gradient_base" : "gradient"), depends);
		});
	}
	void ApplyJitter(Operation const& op) {
		if (op.binding == Binding::Invalid) {
			Invalidate(op, ValueState::Invalid, "invalid_arguments");
			return;
		}
		ValueState failure = ValueState::Known;
		auto progress = op.transform ? Progress(tree, result.operations[*op.transform], context, failure) : std::optional<double>{1};
		run.timed |= field::Jitter;
		EachProperty(run, field::Jitter, [&](Property& previous, Fields key) {
			if (!progress) {
				WriteValue(previous, key, op, {.reason = failure == ValueState::Invalid ? "invalid_time" : "missing_time", .state = failure}, true);
				return;
			}
			bool depends = *progress < 1 || op.parameters.size() < 6;
			if (depends && previous.state != ValueState::Known) {
				WriteValue(previous, key, op, previous, true);
				return;
			}
			Jitter value;
			if (depends && previous.number == 1) value = std::get<Jitter>(result.samples.at({previous.source.value(), key}));
			for (size_t i = 0; i < op.parameters.size() && i < 6; ++i) {
				auto input = IntegerPart(tree.Slice(op.parameters[i]));
				auto units = input ? (i < 4 ? std::abs(*input) * 8 : i == 4 ? *input * 10000 : *input) : 0.;
				if (!input || units < INT32_MIN || units > INT32_MAX) {
					WriteValue(previous, key, op, Value({}, "invalid_number", ValueState::Invalid), depends);
					return;
				}
				if (i == 5) value.seed = static_cast<int>(units);
				else {
					auto& component = i == 4 ? value.period : value.limits[i];
					component = static_cast<int>(WeightedValue(component, units, *progress, context.target));
				}
			}
			result.samples.emplace(std::pair{op.node, key}, value);
			WriteValue(previous, key, op, Value(1, op.transform ? "transform" : "tag"), depends);
		});
	}
	void Distort(Operation const& op) {
		if (op.binding == Binding::Invalid) {
			Invalidate(op, ValueState::Invalid, "invalid_arguments");
			return;
		}
		ValueState failure = ValueState::Known;
		auto progress = op.transform ? Progress(tree, result.operations[*op.transform], context, failure) : std::optional<double>{1};
		if (op.transform) run.timed |= field::Distort;
		else run.timed &= ~field::Distort;
		auto corners = Coordinates<6>(tree, op, true);
		EachProperty(run, field::Distort, [&](Property& previous, Fields key) {
			if (!progress) {
				WriteValue(previous, key, op, {.reason = failure == ValueState::Invalid ? "invalid_time" : "missing_time", .state = failure}, true);
				return;
			}
			if (!corners) {
				WriteValue(previous, key, op, Value({}, "invalid_coordinate", ValueState::Invalid), *progress < 1);
				return;
			}
			if (*progress < 1 && previous.state != ValueState::Known) {
				WriteValue(previous, key, op, previous, true);
				return;
			}
			Distortion value;
			if (*progress < 1 && previous.number == 1) value = std::get<Distortion>(result.samples.at({previous.source.value(), key}));
			for (size_t i = 0; i < corners->size(); ++i)
				value.corners[i] = std::lerp(value.corners[i], (*corners)[i], *progress);
			result.samples.emplace(std::pair{op.node, key}, value);
			WriteValue(previous, key, op, Value(1, op.transform ? "transform" : "tag"), *progress < 1);
		});
	}
	void Scalar(Operation const& op, std::string_view raw) {
		auto name = op.definition->name;
		if (name == "fn") {
			raw = FontFamilyArgument(raw);
		}
		auto first = raw.find_first_not_of(" \t");
		bool empty = first == std::string_view::npos || CombinedScaleReset(op.writes, context.target);
		// The lexical API also accepts lowercase h. Only uppercase H is stripped by these renderers.
		bool channel = (op.definition->writes & (field::Colors | field::Alpha)) != 0;
		bool zero_channel = false;
		if (channel && (raw.starts_with("&h") || EmptyHex(raw))) {
			IssueAt("invalid_scalar", op.node);
			empty = context.target != Target::Libass && EmptyHex(raw);
			zero_channel = !empty && EmptyHex(raw);
		}
		// Mod reads axis scales and sizes as integers, but its two-axis extension accepts fractions.
		auto scalar = [&]() -> std::optional<double> {
			if (name == "blend") {
				static constexpr std::string_view modes[]{"", "over", "add", "sub", "mult", "scr", "diff", "rsub", "isub"};
				if (raw.size() > 2) {
					auto mode = std::ranges::find(modes, raw);
					return mode == std::end(modes) ? 0.0 : static_cast<double>(mode - modes);
				}
				auto mode = IntegerPart(raw);
				if (!mode || *mode < 0 || *mode >= std::size(modes)) return {};
				return mode;
			}
			if (name == "rnds") {
				auto digits = raw.substr(first);
				if (digits.starts_with('+')) digits.remove_prefix(1);
				if (digits.starts_with("0x") || digits.starts_with("0X")) digits.remove_prefix(2);
				int seed = 0;
				auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), seed, 16);
				if (parsed.ec != std::errc{}) return {};
				return seed;
			}
			if (op.binding == Binding::Compatible && (name == "fr" || name == "fs")) {
				auto authored = tree.Slice(tree.Tags()[op.node].name);
				if (authored == "frs" || authored == "fshp" || authored == "fsvp") return 0;
			}
			if (name == "fs") return ReadSizeOrSwitch(op, raw);
			if (IsPoseAxis(op.writes)) {
				return name == "fscx" || name == "fscy" ? SizeOrScale(raw) : ParseTagNumber(raw);
			}
			return ParseTagDecimal(raw);
		};
		bool animated = op.transform && op.definition->transform == TransformMode::Interpolate;
		if (animated && empty) {
			if (!StaticTransformWrite(tree, op, context.target)) {
				Invalidate(op, ValueState::Unsupported, "unsupported_transform");
				return;
			}
			// These resets apply even at progress zero, without reading the previous run.
			animated = false;
		}
		ValueState failure = ValueState::Known;
		auto progress = animated ? Progress(tree, result.operations[*op.transform], context, failure) : std::optional<double>{1};
		if (animated) run.timed |= op.writes;
		if (progress == 0) return;
		// An axis write splits the scalar's provenance until a full two-axis replacement.
		if (op.writes & field::BlurAxes && !(op.writes & field::Blur))
			run.blur = {.reason = "axis_specific_blur", .state = ValueState::Ambiguous};
		bool invalid = false;
		EachProperty(run, op.writes, [&](Property& p, Fields key) {
			bool relative = key == field::Size && !empty && IsRelativeFontSize(raw.substr(first));
			bool fallback = empty;
			auto set = [&](Property next, bool depends = false, std::string_view family = {}) {
				if (!animated && !depends) run.timed &= ~key;
				WriteValue(p, key, op, next, depends, fallback, family);
			};
			if (!progress) {
				// An animated size can cross zero and read the reset style at the endpoint.
				if (key == field::Size && !empty) {
					auto size = scalar();
					fallback = size && (relative ? *size <= -10 : *size <= 0);
				}
				set({.reason = failure == ValueState::Invalid ? "invalid_time" : "missing_time", .state = failure}, true);
				return;
			}
			if (key == field::Font) {
				set(empty ? FromStyle(Baseline(), key, "style_fallback") : Property{.reason = "tag", .state = ValueState::Known},
					false, empty ? std::string_view(Baseline().family) : raw);
				return;
			}
			auto base = DefaultValue(Baseline(), key);
			bool color = key >= field::Color1 && key <= field::Color4;
			bool toggle = key & (field::Italic | field::Underline | field::Strike | field::Weight | field::Orthogonal);
			auto number = base;
			if (!empty) {
				// Mod reads the integer prefix before animation. The other two accept fractions.
				if (key == field::Weight && tree.Slice(tree.Tags()[op.node].name) == "blend") number = 0;
				else if (toggle && key != field::Orthogonal) number = ReadSizeOrSwitch(op, raw);
				else if (key == field::Orthogonal || key == field::Encoding || (key == field::Edge && context.target == Target::VSFilterMod)) number = IntegerPart(raw);
				else if (zero_channel) number = 0;
				else if (color || (key & field::Alpha)) {
					number = ReadOverrideChannel(raw, color);
				}
				else number = scalar();
			}
			if (!empty && number) {
				auto const state = toggle || key == field::Encoding ? FontSwitchState(context.target, key, *number) : ValueState::Known;
				if (state == ValueState::Ambiguous) {
					set(Value({}, "encoding_fallback", ValueState::Ambiguous));
					return;
				}
				if (state == ValueState::Unsupported) {
					IssueAt("unsupported_value", op.node);
					set(Value({}, "unsupported_value", ValueState::Unsupported));
					return;
				}
				if (state == ValueState::Invalid) {
					invalid = true;
					fallback = true;
					set(Value(base, "style_fallback"));
					return;
				}
				if (name == "shad" && *number < 0) {
					invalid = true;
					number = 0;
				}
			}
			if (relative && number) {
				if (!p.number) {
					set(p, true);
					return;
				}
				number = RelativeFontSize(*p.number, *number);
			}
			if (!empty && !number && (key & field::Border) && op.binding == Binding::Invalid) {
				if (raw.find_first_of("()") != std::string_view::npos) {
					set(Value({}, "unsupported_value", ValueState::Unsupported), *progress < 1);
					return;
				}
				auto const& issue = tree.Tags()[op.node].value.issue;
				if (issue && (issue->code == "trailing_characters" || issue->code == "invalid_number"))
					number = ArgToDouble(raw);
			}
			if (!number) {
				invalid = !empty;
				set(empty ? Value({}, "missing_style") : Value({}, "unsupported_value", ValueState::Invalid), *progress < 1);
				return;
			}
			// Mod stores path strengths in eighths of a pixel and the seed as an integer.
			auto scale = key & field::RandomAxes ? 8. : 1.;
			if (*progress < 1 && !p.number) {
				set(p, true);
				return;
			}
			if (*progress < 1 && (color || (key & field::Alpha))) {
				set(InterpolateChannels(*p.number, *number, *progress, color, context.target), true);
				return;
			}
			if (*progress < 1 && (key & (field::Edge | field::RandomAxes | field::RandomSeed))) {
				number = WeightedValue(*p.number * scale, *number * scale, *progress, context.target) / scale;
			}
			else {
				number = SampleNumericChannel(key, p.number.value_or(*number), *number, *progress);
			}
			if (!std::isfinite(*number)) {
				set(Value({}, "invalid_number", ValueState::Invalid), relative || *progress < 1);
				return;
			}
			if (key & (field::RandomAxes | field::RandomSeed)) {
				auto units = std::trunc(*number * scale);
				if (units < INT32_MIN || units > INT32_MAX) {
					set(Value({}, "invalid_number", ValueState::Invalid), *progress < 1);
					return;
				}
				number = units / scale;
			}
			if (key == field::Edge) {
				// libass converts out-of-range values to INT32_MIN before clamping.
				if (context.target == Target::Libass) {
					auto rounded = std::trunc(*number + 0.5);
					number = rounded > INT32_MAX ? 0. : std::clamp(rounded, 0., 127.);
				}
				else if (context.target == Target::VSFilterMod) number = std::trunc(*number + 0.5);
			}
			if (key == field::Size && *number <= 0) {
				fallback = true;
				number = base;
			}
			if (key & (field::Blur | field::BlurAxes)) {
				*number = std::max(*number, 0.);
			}
			if (key == field::Blur && context.target == Target::Libass) *number = std::min(*number, 100.);
			set(Value(number, fallback ? "style_fallback" : op.transform ? "transform"
																	  : "tag"),
				relative || *progress < 1);
		});
		if (invalid && !tree.Tags()[op.node].value.issue) IssueAt("invalid_scalar", op.node);
	}
	std::optional<size_t>& LineSlot(Operation const& op) {
		if (op.writes == field::Origin) return result.origin;
		if (op.writes == field::Fade) return result.fade;
		return result.vector_clip;
	}
	void ApplyInline(Operation& op) {
		using namespace agi::util::strings;
		if (op.writes == field::Karaoke) {
			CursorTag(op, tree.Slice(op.argument));
			return;
		}
		bool closing = tree.Slice(op.consumed).starts_with("</");
		if (closing || op.definition) {
			run.timed &= ~op.writes;
			EachProperty(run, op.writes, [&](Property& p, Fields key) {
				WriteValue(p, key, op, closing ? FromStyle(context.event, key, "event_style") : Value(1, "markup"), false, false, context.event.family);
			});
			return;
		}
		for (size_t i = 0; i < op.parameters.size(); i += 2) {
			auto name = tree.Slice(op.parameters[i]);
			auto raw = tree.Slice(op.parameters[i + 1]);
			if (raw.empty()) continue;
			Fields mask = 0;
			if (iequals(name, "face")) mask = field::Font;
			else if (iequals(name, "size")) mask = field::Size;
			else if (iequals(name, "color")) mask = field::Color1;
			else if (iequals(name, "outline-color")) mask = field::Color3;
			else if (iequals(name, "shadow-color")) mask = field::Color4;
			else if (iequals(name, "outline-level")) mask = field::Border;
			else if (iequals(name, "shadow-level")) mask = field::Shadow;
			else continue;
			op.writes |= mask;
			bool relative = mask == field::Size && (raw.front() == '+' || raw.front() == '-');
			if (!relative) run.timed &= ~mask;
			EachProperty(run, mask, [&](Property& p, Fields key) {
				if (key == field::Font) {
					WriteValue(p, key, op, {.reason = "markup", .state = ValueState::Known}, false, false, to_lower_copy(raw));
					return;
				}
				if (key & field::Colors) {
					auto color = InlineColor(raw);
					WriteValue(p, key, op, Value(color, color ? "markup" : "invalid_markup_color", ValueState::Invalid));
					return;
				}
				auto number = IntegerPart(raw);
				// Both readers subtract the already signed value for a leading minus.
				if (relative && number && p.number) number = *p.number + std::abs(*number);
				WriteValue(p, key, op, relative && !p.number ? p : Value(number, "markup", ValueState::Invalid), relative);
			});
		}
	}
	void Apply(Operation& op) {
		if (context.target == Target::VSFilterMod && context.renderer_script) {
			op.binding = Binding::Unsupported;
			op.reads = op.writes = field::All;
			Invalidate(op, ValueState::Unsupported, "unsupported_renderer_script");
			return;
		}
		if (op.binding == Binding::Ignored) return;
		if (op.definition && op.definition->name == "lua") {
			if (op.binding == Binding::Invalid) Invalidate(op, ValueState::Invalid, "invalid_arguments");
			else Invalidate(op, ValueState::Unsupported, "unsupported_renderer_script");
			return;
		}
		if (!op.definition || op.binding == Binding::Unsupported) {
			Invalidate(op, op.binding == Binding::Ambiguous ? ValueState::Ambiguous : ValueState::Unsupported, op.transform ? "unsupported_transform" : "unsupported_tag");
			return;
		}
		auto name = op.definition->name;
		auto raw = tree.Slice(op.argument);
		if (name == "t") {
			if (op.binding == Binding::Invalid) Invalidate(op, ValueState::Invalid, "invalid_transform");
			return;
		}
		if (op.definition->writes == field::Position) {
			Place(op);
			return;
		}
		if (op.writes == field::Alignment) {
			Align(op);
			return;
		}
		if (op.definition->scope == Scope::Line) {
			if (result.uncertain_line & op.writes) return;
			if (op.binding == Binding::Invalid) {
				// libass can consume a fade up to the block boundary without ')'.
				if (op.writes == field::Fade && !result.fade && raw.find('(') != raw.npos && raw.find(')') == raw.npos) {
					Invalidate(op, ValueState::Invalid, "invalid_arguments");
					return;
				}
				// Bad arity consumes no slot. Defer the unresolved result until a
				// later valid operation has had a chance to supply the geometry.
				IssueAt("invalid_arguments", op.node);
				if (op.writes == field::Origin || op.writes == field::Clip)
					rejected_geometry.emplace_back(op.writes, Property{.source = op.node, .reason = "invalid_arguments", .state = ValueState::Invalid});
				return;
			}
			if (name == "movevc") {
				if (result.vector_motion) IssueAt("occupied_line_property", op.node, result.vector_motion);
				else result.vector_motion = op.node;
				return;
			}
			if (op.writes == field::Clip && op.parameters.size() == 4) {
				Property next{.reason = "line_slot", .state = ValueState::Known};
				result.timed_clip = op.transform.has_value();
				auto values = Coordinates<4>(tree, op);
				auto grid = values;
				if (context.target == Target::Unspecified) grid.reset();
				if (grid) {
					for (size_t i = 0; i < grid->size(); ++i) {
						// pinterf adds half before truncating, even for negative coordinates.
						auto value = context.target == Target::VSFilter
							? std::optional{std::trunc((*grid)[i] + 0.5)}
							: IntegerPart(tree.Slice(op.parameters[i]));
						if (!value || *value < INT32_MIN || *value > INT32_MAX) {
							grid.reset();
							break;
						}
						(*grid)[i] = *value;
					}
				}
				bool depends = false;
				if (op.transform) {
					ValueState failure = ValueState::Known;
					auto progress = Progress(tree, result.operations[*op.transform], context, failure);
					auto before = result.RectangleClip();
					bool inverse = name == "iclip";
					// The mode switches immediately. Only the four coordinates interpolate.
					if (progress == 0 && inverse == (before && before->inverse)) return;
					depends = !progress || *progress < 1;
					if (!progress)
						next = {.reason = failure == ValueState::Invalid ? "invalid_time" : "missing_time", .state = failure};
					else if (depends) {
						if (!before && !result.rectangle_clip.source && context.play_width > 0 && context.play_height > 0)
							before = ClipRectangle{.coordinates = {0, 0, static_cast<double>(context.play_width), static_cast<double>(context.play_height)},
								.inverse = false, .source = op.node};
						if (!before)
							next = result.rectangle_clip.source ? result.rectangle_clip : Property{.reason = "missing_resolution"};
						else if (*progress == 0) {
							values = before->coordinates;
							grid = result.rectangle_clip.source ? result.clip_grid : values;
						}
						else if (values) {
							auto previous = result.rectangle_clip.source ? result.clip_grid : std::optional{before->coordinates};
							if (!previous) grid.reset();
							for (size_t i = 0; i < values->size(); ++i) {
								(*values)[i] = std::lerp(before->coordinates[i], (*values)[i], *progress);
								if (grid) (*grid)[i] = std::trunc((1 - *progress) * (*previous)[i] + *progress * (*grid)[i]);
							}
						}
					}
				}
				if (!values) {
					IssueAt("invalid_coordinate", op.node);
					next = {.reason = "invalid_coordinate", .state = ValueState::Invalid};
				}
				if (values && next.state == ValueState::Known) {
					result.clip_coordinates = *values;
					result.clip_grid = grid;
				}
				WriteValue(result.rectangle_clip, field::Clip, op, next, depends);
				return;
			}
			if (op.writes == field::Clip && op.transform) {
				Invalidate(op, ValueState::Unsupported, "unsupported_transform");
				return;
			}
			auto& slot = LineSlot(op);
			if (slot)
				IssueAt("occupied_line_property", op.node, slot);
			else if ((op.writes == field::Origin && op.parameters.size() == 2 && !Coordinates<2>(tree, op)) ||
				(op.writes == field::Clip && !ClipScale(tree, op)))
				Invalidate(op, ValueState::Invalid, "invalid_coordinate");
			else if (op.writes == field::Clip && !CompleteClipPath(tree, op))
				Invalidate(op, ValueState::Invalid, "invalid_arguments");
			else
				slot = op.node;
			return;
		}
		if (op.definition->scope == Scope::Cursor) {
			CursorTag(op, raw);
			return;
		}
		if (name == "r") {
			Reset(op, raw);
			return;
		}
		if (name == "jitter") ApplyJitter(op);
		else if (name == "distort") Distort(op);
		else if (op.definition->writes & field::Images) ApplyTexture(op);
		else if (op.definition->writes & field::Gradients) ApplyGradient(op);
		else {
			Scalar(op, raw);
			if (context.target == Target::VSFilterMod && (op.writes & (field::Alpha | field::Colors))) ApplyGradient(op);
		}
	}
	void InitializeRun() {
		bool const selected = context.target != Target::Unspecified;
		if (context.target == Target::VSFilterMod) {
			run.mod_style.resize(std::popcount(field::ModStyle));
		}
		current = context.event;
		run.cursor.drawing = Value(0, "drawing");
		run.cursor.baseline = Value(0, "baseline");
		result.effect = BindEffect(context.target, context.input, context.effect, tree.Source());
		auto wrap = result.effect.OverridesX() ? std::optional<int>{2} : context.wrap;
		run.cursor.wrap = wrap ? Value(wrap, "wrap") : Property{.reason = "missing_wrap"};
		EachProperty(run, field::Style | field::ModStyle, [&](Property& p, Fields key) { p = selected ? FromStyle(current, key, "event_style") : Property{.reason = "missing_target"}; });
		if (selected) run.font.family = FontFamily(current.family);
		result.alignment = selected ? Value(current.alignment, "event_style") : Property{.reason = "missing_target"};
		if (!selected) {
			result.issues.push_back({.code = "missing_target", .span = {}});
		}
	}
	void RecoverDamage(TextSpan span, auto& emit_run) {
		if (!result.damage) {
			result.damage = span.start;
		}
		result.issues.push_back({.code = "damaged_source", .span = span});
		// All three renderers keep an unmatched final opening brace as literal
		// content. The damage marker still protects the source from editing.
		if (span.End() == tree.Source().size() && !tree.Diagnostics().empty() && tree.Diagnostics().back().code == "missing_close_brace") {
			run.text = span;
			emit_run(run);
			return;
		}
		InvalidateLine(line_fields, Value({}, "damaged_source", ValueState::Invalid));
		// Damage has no operation to record. Retain the last possible inputs
		// until a definite replacement, without changing already emitted runs.
		run.font.family = {};
		InvalidateRun(field::All, ValueState::Invalid, [](Property& p, Fields) {
			p = {.source = p.source, .reason = "damaged_source", .state = ValueState::Invalid,
				.script_dependent = p.script_dependent, .history = p.history};
		});
	}
	void ProjectContent(TextSpan span, std::span<Operation> operations, auto& emit_run) {
		auto start = span.start;
		auto emit = [&](size_t end) {
			if (start == end) {
				return;
			}
			run.text = {.start = start, .length = end - start};
			emit_run(run);
		};
		for (auto& op : operations) {
			if (op.binding == Binding::Ignored) {
				continue;
			}
			emit(op.consumed.start);
			ApplyInline(op);
			start = op.consumed.End();
		}
		emit(span.End());
	}
	void FinalizeLine() {
		if (result.vector_clip && result.vector_motion) {
			result.vector_offset = SampleModMotion(result.operations[*result.vector_motion]);
		}
		if (result.origin && result.operations[*result.origin].parameters.size() > 2) {
			result.moving_origin = SampleModMotion(result.operations[*result.origin]);
		}
		for (auto const& [key, value] : rejected_geometry) {
			// A rejected command leaves a gap only if no valid slot won anywhere on the line.
			bool const occupied = key == field::Origin ? result.origin.has_value() : result.vector_clip || result.rectangle_clip.source;
			if ((result.uncertain_line & key) != 0 || occupied) {
				continue;
			}
			result.uncertain_line |= key;
			result.line_gaps.emplace_back(key, value);
		}
		if (result.effect.Active()) {
			result.uncertain_line |= field::Position;
			result.line_gaps.emplace_back(field::Position, Value({}, "scrolling_effect", ValueState::Unsupported));
		}
		if ((result.uncertain_line & field::Position) != 0) {
			result.position.reset();
			std::erase_if(result.issues, [](Issue const& issue) { return issue.code == "occupied_position"; });
		}
	}
	// A run is borrowed until the next write. Only full evaluations need to retain every copy.
	void EvaluateRuns(auto&& emit_run) {
		InitializeRun();
		size_t next = 0;
		for (size_t b = 0; b < tree.Blocks().size(); ++b) {
			auto const& block = tree.Blocks()[b];
			auto const first = next;
			while (next < result.operations.size() && tree.Tags()[next].block == b) {
				++next;
			}
			auto operations = std::span(result.operations).subspan(first, next - first);
			if (block.kind == BlockKind::Text || block.kind == BlockKind::Drawing) {
				ProjectContent(block.span, operations, emit_run);
			}
			else if (context.target != Target::Unspecified) {
				if (block.kind == BlockKind::Error) {
					RecoverDamage(block.span, emit_run);
				}
				for (auto& op : operations) {
					Apply(op);
				}
			}
		}
		FinalizeLine();
	}
};
}
unsigned Gradient::At(double x, double y) const {
	if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1)) throw std::invalid_argument("outside_gradient");
	unsigned result = 0;
	for (unsigned shift : {0u, 8u, 16u}) {
		auto channel = [&](size_t i) { return (corners[i] >> shift) & 255u; };
		auto value = channel(0) * (1 - x) * y + channel(1) * x * y + channel(2) * (1 - y) * (1 - x) + channel(3) * x * (1 - y);
		result |= static_cast<unsigned>(value) << shift;
	}
	return result;
}

std::array<double, 2> Jitter::Offset(int video_ms) const {
	// Match the tested Windows Mod runtime without touching the process-wide CRT generator.
	auto bucket = static_cast<int64_t>(video_ms) * 10000 / (period ? period : 1);
	auto state = static_cast<uint32_t>(seed + bucket) * 100u;
	auto axis = [&](size_t i) {
		auto amplitude = static_cast<unsigned>(limits[i]) + limits[i + 1];
		if (!amplitude) return 0.;
		state = state * 214013u + 2531011u;
		auto sample = ((state >> 16) & 0x7fff) % amplitude;
		return (static_cast<int>(sample) - limits[i]) / 8.;
	};
	return {axis(0), axis(2)};
}

std::array<double, 2> Distortion::Map(double u, double v) const {
	auto axis = [&](size_t i) {
		return u * (1 - v) * corners[i] + u * v * corners[i + 2] + (1 - u) * v * corners[i + 4];
	};
	return {axis(0), axis(1)};
}

Property const& Run::At(Fields key) const {
	if (!std::has_single_bit(key) || !(key & (field::Style | field::ModStyle))) throw std::invalid_argument("expected_style_field");
	if (key & field::ModStyle) return mod_style.at(std::countr_zero(key) - std::countr_zero(field::ShiftX));
	Property const *value = nullptr;
	EachProperty(*this, key, [&](Property const& p, Fields) { value = &p; });
	return *value;
}

std::optional<double> StyleValues::Number(Fields key) const {
	if (key == field::Alignment) return alignment;
	return DefaultValue(*this, key);
}

double SampleNumericChannel(Fields key, double current, double target, double progress) {
	auto const value = progress == 1.0 ? target : std::lerp(current, target, progress);
	if ((key & (field::Border | field::Scale)) != 0 && std::isfinite(value)) {
		return std::max(value, 0.0);
	}
	return value;
}

std::optional<double> TransformProgress(double elapsed, double start, double end, double acceleration) {
	if (!std::isfinite(acceleration) || acceleration <= 0) {
		return {};
	}
	if (elapsed < start) {
		return 0;
	}
	if (elapsed >= end) {
		return 1;
	}
	auto const fraction = (elapsed - start) / (end - start);
	if (!std::isfinite(fraction)) {
		return {};
	}
	return std::pow(fraction, acceleration);
}

FadeEnvelope ResolveFade(std::span<std::string_view const> arguments, std::optional<int> duration) {
	FadeEnvelope result;
	auto& values = result.values;
	if (arguments.size() == 2) {
		values = {255, 0, 255, -1, 0, 0, -1};
	}
	else if (arguments.size() != values.size()) {
		return result;
	}
	for (size_t i = 0; i < arguments.size(); ++i) {
		auto const value = ParseTagInteger(arguments[i]);
		if (!value) {
			return result;
		}
		auto const slot = arguments.size() == 2 ? i + 4 : i;
		if (slot < 3 && (*value < 0 || *value > 255)) {
			result.status = FadeStatus::AlphaOutOfRange;
			return result;
		}
		values[slot] = *value;
	}
	// Both spellings accept the pair of -1 sentinels in the long form.
	if (UsesFadeDurations(values[3], values[6])) {
		if (!duration) {
			result.status = FadeStatus::MissingDuration;
			return result;
		}
		values[3] = 0;
		values[6] = *duration;
		values[5] = *duration - values[5];
	}
	result.status = FadeStatus::Resolved;
	return result;
}

std::vector<std::string_view> ExactPlacementArguments(std::string_view command) {
	auto const open = command.find('(');
	auto const name = command.substr(0, open);
	if ((name != "move" && name != "pos" && name != "org") || open == std::string_view::npos || !command.ends_with(')')) {
		return {};
	}
	auto const region = command.substr(open + 1, command.size() - open - 2);
	auto args = SplitLibassArgs(region);
	auto const& def = *Lookup(name);
	if (!ValidArity(def, args.size(), Target::Libass) || static_cast<size_t>(std::ranges::count(region, ',')) + 1 != args.size()) {
		return {};
	}
	for (size_t i = 0; i < args.size(); ++i) {
		if (i < 4 ? !ParseTagDecimal(args[i]) : !ParseTagInteger(args[i])) {
			return {};
		}
	}
	return args;
}

std::optional<double> ParseIntegralClipEdge(std::string_view text) {
	return IntegerPart(text, Fraction::RequireZero);
}

ClipSelection SelectClips(SyntaxTree const& tree, std::span<Operation const> operations) {
	ClipSelection result;
	// An escaped block may be absent from the syntax tree altogether.
	std::string_view const source = tree.Source();
	if (source.find("\\{") != std::string_view::npos) {
		for (size_t offset = 0;;) {
			auto const [open, close] = agi::ass::NextBraceBlock(source, offset, agi::ass::BraceMode::Raw);
			if (close == std::string_view::npos) break;
			offset = close + 1;
			if (!agi::ass::LibassEscapesOpening(source, open)) {
				continue;
			}
			ScanRawTags(source.substr(open + 1, close - open - 1), [&](auto const& tag) {
				if (tag.name.starts_with("clip") || tag.name.starts_with("iclip")) result.exact = false;
			});
		}
	}
	for (auto const& op : operations) {
		if (!op.definition || (op.definition->name != "clip" && op.definition->name != "iclip") || tree.Tags()[op.node].parent) {
			continue;
		}
		if (op.binding != Binding::Exact) {
			result.exact = false;
		}
		if (op.binding != Binding::Exact && op.binding != Binding::Compatible) {
			continue;
		}
		if (op.parameters.size() == 4) {
			result.rectangle = &op;
			result.rectangle_edges.emplace();
			for (size_t i = 0; i < op.parameters.size(); ++i) {
				auto const edge = ParseIntegralClipEdge(tree.Slice(op.parameters[i]));
				if (!edge) {
					result.exact = false;
					result.rectangle_edges.reset();
					break;
				}
				(*result.rectangle_edges)[i] = static_cast<int>(*edge);
			}
		}
		else if (op.parameters.size() == 1 || op.parameters.size() == 2) {
			auto const scale = ClipScale(tree, op);
			if (!scale) result.exact = false;
			if (!result.path) {
				result.path = &op;
				if (scale) result.path_scale = *scale;
			}
		}
	}
	return result;
}

StaticPose LeadingPose(SyntaxTree const& tree, std::vector<Operation> operations, StaticPose style) {
	Context context{.target = Target::Libass};
	context.event.scale_x = style.scale_x;
	context.event.scale_y = style.scale_y;
	context.event.attributes.angle_z = style.angle_z;
	Evaluator evaluator{.result = {.mode = EvaluateMode::ValuesOnly, .target = context.target, .operations = std::move(operations)}, .context = context, .tree = tree};
	evaluator.current = context.event;
	auto const first = std::ranges::find_if(tree.Blocks(), [](Block const& block) {
		return block.kind == BlockKind::Text || block.kind == BlockKind::Drawing;
	});
	for (auto& op : evaluator.result.operations) {
		if (first != tree.Blocks().end() && op.consumed.start >= first->span.start) {
			break;
		}
		if (tree.Tags()[op.node].parent || op.definition == nullptr) {
			continue;
		}
		if (op.definition->name == "r" || IsPoseAxis(op.definition->writes)) {
			evaluator.Apply(op);
		}
	}
	auto const& run = evaluator.run;
	auto const& a = run.attributes;
	return {.angle_x = a.angle_x.number.value_or(0), .angle_y = a.angle_y.number.value_or(0),
		.angle_z = a.angle_z.number.value_or(style.angle_z), .scale_x = run.scale_x.number.value_or(style.scale_x),
		.scale_y = run.scale_y.number.value_or(style.scale_y), .shear_x = a.shear_x.number.value_or(0), .shear_y = a.shear_y.number.value_or(0)};
}

namespace {
Evaluator StartEvaluation(Snapshot const& view, Context const& context, EvaluateMode mode,
	std::vector<Operation> const* bound = nullptr) {
	return Evaluator{.result = {.mode = mode, .tree = view, .target = context.target,
		.operations = bound != nullptr ? *bound : Bind(*view, context.target),
		.relative_ms = context.relative_ms, .duration_ms = context.duration_ms, .video_ms = context.video_ms}, .context = context, .tree = *view};
}
}

BoundDialogue::BoundDialogue(Snapshot const& tree, Target target)
: source(tree), view(TargetView(tree, target)), target(target), operations(Bind(*view, target)) {
	// Scale and path syntax depend only on the target view. Occupancy and
	// diagnostics still belong to each evaluation.
	for (auto& op : operations) {
		if (op.writes != field::Clip || op.transform || !ClipScale(*view, op)) continue;
		op.complete_clip_path = CompleteClipPath(*view, op);
		if (*op.complete_clip_path) break;
	}
}

Evaluation Evaluate(Snapshot const& tree, Context const& context, EvaluateMode mode, BoundDialogue const* bound) {
	if (bound != nullptr && (bound->source != tree || bound->target != context.target)) {
		throw std::invalid_argument("mismatched dialogue binding");
	}
	auto evaluator = bound != nullptr ? StartEvaluation(bound->view, context, mode, &bound->operations)
		: StartEvaluation(TargetView(tree, context.target), context, mode);
	evaluator.EvaluateRuns([&](Run const& run) {
		if (mode != EvaluateMode::DiagnosticsOnly) evaluator.result.runs.push_back(run);
	});
	return std::move(evaluator.result);
}

std::optional<bool> HasVerticalText(Snapshot const& tree, Context const& context) {
	auto evaluator = StartEvaluation(TargetView(tree, context.target), context, EvaluateMode::ValuesOnly);
	bool unknown = false;
	bool vertical = false;
	evaluator.EvaluateRuns([&](Run const& run) {
		auto const level = run.cursor.drawing.number;
		if (level && *level > 0) return;
		if (!level || run.font.state != ValueState::Known) unknown = true;
		else vertical |= run.font.family.get().starts_with('@');
	});
	if (unknown && !vertical) return std::nullopt;
	return vertical;
}

namespace {
// libass ass_event_has_hard_overrides uses a separate prefix scan, including
// invalid commands and unfinished blocks. Its outer scan consumes escaped pairs.
std::optional<size_t> HardOverrideByte(std::string_view text) {
	for (size_t start = 0; start < text.size();) {
		auto const [open, close] = agi::ass::NextBraceBlock(text, start, agi::ass::BraceMode::Source);
		if (open == std::string_view::npos) {
			break;
		}
		auto const block = text.substr(open + 1, close - open - 1);
		for (auto pos = block.find('\\'); pos != std::string_view::npos; pos = block.find('\\', pos + 1)) {
			auto const command = block.substr(pos + 1);
			// The p prefix also covers pos and pbo.
			if (command.starts_with('p') || command.starts_with("move") || command.starts_with("clip") ||
				command.starts_with("iclip") || command.starts_with("org")) {
				return open + 1 + pos;
			}
		}
		if (close == std::string_view::npos) {
			break;
		}
		start = close + 1;
	}
	return {};
}

bool LateFade(Evaluation const& line) {
	return line.target == Target::Libass && line.fade && !line.runs.empty() &&
		line.runs.front().text.start < line.operations[*line.fade].consumed.start;
}
}

LayoutFacts Evaluation::Layout() const {
	if (target == Target::Libass) {
		auto const byte = HardOverrideByte(tree->Source());
		return {.level = byte ? PositionLevel::Hard : PositionLevel::None, .byte = byte, .late_fade = LateFade(*this)};
	}
	if (target != Target::VSFilter) {
		return {};
	}
	if (effect.OverridesY()) {
		return {.level = PositionLevel::Hard};
	}
	// ParseSSATag consumes the final modifier list even when its timing
	// failed strict syntax validation. This scan never creates writable nodes.
	LayoutFacts facts{.level = PositionLevel::None};
	auto classify = [&](RawTag const& tag) {
		auto const *def = RecognizeEditorPrefix(tag.name);
		if (def == nullptr || facts.level == PositionLevel::Hard) {
			return;
		}
		auto const fields = def->writes;
		auto const byte = static_cast<size_t>(tag.bytes.data() - tree->Source().data());
		if ((fields & (field::Position | field::Origin | field::Clip | field::Drawing | field::Baseline)) != 0) {
			facts = {.level = PositionLevel::Hard, .byte = byte};
		}
		else if (!facts.byte && (IsPoseAxis(fields) || fields == field::Size || fields == field::Spacing || fields == field::Karaoke)) {
			facts = {.level = PositionLevel::Soft, .byte = byte};
		}
	};
	for (auto const& block : tree->Blocks()) {
		if (block.kind != BlockKind::Override) {
			continue;
		}
		auto const body = tree->Slice(block.span).substr(1, block.span.length - 2);
		bool const complete = ScanStandardTags(body, classify, [](std::string_view) {});
		// Unread modifiers can raise a lower level, but cannot undo Hard.
		if (facts.level == PositionLevel::Hard) {
			return facts;
		}
		if (!complete) {
			return {};
		}
	}
	return facts;
}

namespace {
bool InScope(Evaluation const& line, Run const& run, Operation const& op, Fields key) {
	if (!(op.writes & key)) return false;
	if (key & (field::Position | field::Alignment | field::Origin | field::Clip)) return true;
	if (key == field::Fade && line.target != Target::Libass) return true;
	return run.text.start >= op.consumed.End();
}

Fields GapsAt(Evaluation const& line, Run const& run) {
	if (line.target == Target::Unspecified) return field::All;
	auto gaps = line.uncertain_line;
	if ((gaps & field::Fade) && line.target == Target::Libass && (!line.damage || run.text.start < *line.damage)) {
		for (auto const& [mask, gap] : line.line_gaps)
			if ((mask & field::Fade) && InScope(line, run, line.operations[*gap.source], field::Fade)) return gaps;
		gaps &= ~field::Fade;
	}
	return gaps;
}

Property Gap(Evaluation const& line, Fields key) {
	if (line.target == Target::Unspecified) return {.reason = "missing_target"};
	if (line.damage) return Value({}, "damaged_source", ValueState::Invalid);
	for (auto const& gap : line.line_gaps)
		if (gap.first & key) return gap.second;
	return Value({}, "uncertain_line", ValueState::Ambiguous);
}

ValueState BindingState(Binding binding) {
	switch (binding) {
		case Binding::Ambiguous: return ValueState::Ambiguous;
		case Binding::Invalid: return ValueState::Invalid;
		case Binding::Unsupported:
		case Binding::Unknown: return ValueState::Unsupported;
		default: return ValueState::Known;
	}
}

// The same effective slots feed both directions. A line slot records occupancy,
// not a rendered mask. For karaoke the numeric value is the cumulative end.
template <class F>
void EachFact(Evaluation const& line, Run const& run, Fields mask, F visit) {
	EachProperty(run, mask, visit);
	if (mask & field::Alignment) visit(line.alignment, field::Alignment);
	if (!(mask & ~(field::Style | field::Alignment))) return;
	auto slot = [&](Fields key, std::optional<size_t> node, Property value) {
		if (!(mask & key)) return;
		if (node) value.source = *node;
		if (node && value.state != ValueState::Known) {
			auto state = BindingState(line.operations[*node].binding);
			if (state != ValueState::Known) value.state = state;
		}
		visit(value, key);
	};
	if ((mask & field::Position) && line.placement) {
		Property value{.reason = "position", .state = line.position ? ValueState::Known : ValueState::MissingContext};
		if (line.operations[*line.placement].writes & field::Depth)
			value = Value({}, "mod_position_projection", ValueState::Unsupported);
		else if (!line.position) value.reason = "missing_time";
		slot(field::Position, line.placement, value);
	}
	Property occupied{.reason = "line_slot", .state = ValueState::Known};
	if (line.origin) slot(field::Origin, line.origin, Property{.reason = line.moving_origin.reason, .state = line.moving_origin.state});
	if ((mask & field::Clip) && line.rectangle_clip.source) visit(line.rectangle_clip, field::Clip);
	if (line.vector_clip) {
		slot(field::Clip, line.vector_clip, occupied);
		if (line.vector_motion) slot(field::Clip, line.vector_motion, Property{.reason = line.vector_offset.reason, .state = line.vector_offset.state});
	}
	if (line.fade && InScope(line, run, line.operations[*line.fade], field::Fade)) {
		// libass applies fade when it starts a combined bitmap. A late fade
		// alone does not force a new bitmap (ass_render.c, split_style_runs).
		slot(field::Fade, line.fade, LateFade(line) ? Value({}, "fade_run_boundary", ValueState::Unsupported) : occupied);
	}
	auto const& c = run.cursor;
	if (mask & field::Drawing) visit(c.drawing, field::Drawing);
	if (mask & field::Baseline) visit(c.baseline, field::Baseline);
	if (mask & field::Wrap) visit(c.wrap, field::Wrap);
	if (mask & field::Karaoke) {
		auto value = Value(c.karaoke_end, c.karaoke_reason, c.karaoke_state);
		value.script_dependent = c.karaoke_script_dependent;
		slot(field::Karaoke, c.karaoke_source, value);
	}
}

// A reset or transform can contribute through several paths to one value.
void NormalizeInputs(std::vector<size_t>& inputs) {
	std::ranges::sort(inputs, std::ranges::greater{});
	auto duplicates = std::ranges::unique(inputs);
	inputs.erase(duplicates.begin(), duplicates.end());
}

template <class F>
void Inputs(Evaluation const& line, Property const& p, F visit) {
	auto visit_source = [&](PropertyIndex source) {
		if (!source) return;
		visit(*source);
		for (auto node = line.operations[*source].transform; node; node = line.operations[*node].transform) visit(*node);
	};
	visit_source(p.source);
	for (auto index = p.history; index;) {
		auto const& write = line.writes[*index];
		if (write.style_source) visit(*write.style_source);
		if (!write.reads_previous) break;
		visit_source(write.before.source);
		index = write.before.history;
	}
}
}

std::vector<TextSpan> Impact::Spans() const {
	std::vector<TextSpan> spans;
	for (auto const& range : ranges)
		if (spans.empty() || spans.back() != range.text) spans.push_back(range.text);
	return spans;
}

std::optional<std::array<double, 3>> Evaluation::AuthoredPosition3D() const {
	if (target != Target::VSFilterMod || !placement || (uncertain_line & field::Position)) return {};
	auto const& op = operations.at(*placement);
	if (op.binding != Binding::Exact || !(op.writes & field::Depth)) return {};
	return Coordinates<3>(*tree, op);
}

std::optional<Anchor> Evaluation::OriginPoint() const {
	if (!origin || (uncertain_line & field::Origin)) return {};
	auto const& op = operations.at(*origin);
	if (op.binding != Binding::Exact && op.binding != Binding::Compatible) {
		return {};
	}
	if (op.parameters.size() > 2) return moving_origin.point;
	auto point = Coordinates<2>(*tree, op);
	if (!point) return {};
	return Anchor{.x = (*point)[0], .y = (*point)[1], .source = *origin};
}

std::optional<ClipRectangle> Evaluation::RectangleClip() const {
	if (!rectangle_clip.source || rectangle_clip.state != ValueState::Known || (uncertain_line & field::Clip)) return {};
	auto const& op = operations.at(*rectangle_clip.source);
	if (op.binding != Binding::Exact) return {};
	return ClipRectangle{.coordinates = clip_coordinates, .inverse = op.definition->name == "iclip", .source = op.node};
}

std::optional<ClipRectangle> Evaluation::RectangleClipGrid() const {
	auto rect = RectangleClip();
	if (!rect || !clip_grid) return {};
	rect->coordinates = *clip_grid;
	return rect;
}

std::optional<ClipPath> Evaluation::VectorClip() const {
	if (!vector_clip || vector_offset.state != ValueState::Known || (uncertain_line & field::Clip)) return {};
	auto const& op = operations.at(*vector_clip);
	if (op.binding != Binding::Exact || op.transform) return {};
	auto scale = ClipScale(*tree, op);
	if (!scale) return {};
	return ClipPath{.path = op.parameters.back(), .scale = *scale, .inverse = op.definition->name == "iclip", .source = op.node, .offset = vector_offset.point};
}

namespace {
std::optional<double> ComposeAlpha(double alpha, double amount) {
	if (!(alpha >= 0 && alpha <= 255) || std::trunc(alpha) != alpha) return {};
	// Both mult_alpha and MulDiv round the product to the nearest byte.
	return alpha + amount - std::round(alpha * amount / 255);
}

Property FadeAt(Evaluation const& line, Operation const& op) {
	std::array<std::string_view, 7> args{};
	if (op.parameters.size() > args.size()) {
		return Value({}, "invalid_arguments", ValueState::Invalid);
	}
	for (size_t i = 0; i < op.parameters.size(); ++i) {
		args[i] = line.tree->Slice(op.parameters[i]);
	}
	auto const fade = ResolveFade(std::span(args).first(op.parameters.size()), line.duration_ms);
	return SampleFade(fade, line.relative_ms);
}
}

Property SampleFade(FadeEnvelope const& fade, std::optional<int> time) {
	switch (fade.status) {
		case FadeStatus::InvalidArguments: return {.reason = "invalid_arguments", .state = ValueState::Invalid};
		case FadeStatus::AlphaOutOfRange: return {.reason = "fade_range", .state = ValueState::Unsupported};
		case FadeStatus::MissingDuration: return {.reason = "missing_time"};
		case FadeStatus::Resolved: break;
	}
	auto const& [a, b, c, t1, t2, t3, t4] = fade.values;
	if (t3 < INT32_MIN || t3 > INT32_MAX || t2 - t1 > INT32_MAX || t4 - t3 > INT32_MAX)
		return {.reason = "fade_range", .state = ValueState::Unsupported};
	if (!time) return {.reason = "missing_time"};
	int now = *time;
	auto interpolate = [now](double from, double to, double start, double end) {
		auto f = (now - start) / (end - start);
		return std::trunc(from * (1 - f) + to * f);
	};
	double alpha = c;
	if (now < t1)
		alpha = a;
	else if (now < t2)
		alpha = interpolate(a, b, t1, t2);
	else if (now < t3)
		alpha = b;
	else if (now < t4)
		alpha = interpolate(b, c, t3, t4);
	return {.number = alpha, .reason = "fade", .state = ValueState::Known};
}

namespace {
bool UsesMotionClock(Evaluation const& line, Operation const& op) {
	// Only a winning line slot samples its event clock, even inside a transform.
	return (line.placement == op.node && op.definition != nullptr && op.definition->motion_arguments != 0) ||
		(line.origin == op.node && op.parameters.size() > 2);
}

Fields TimedFields(Evaluation const& line, Operation const& op) {
	auto const node = op.node;
	Fields fields = 0;
	if (op.definition != nullptr && op.definition->shape == Shape::Transform) {
		// Bound descendants are contiguous and refer back to their clock.
		// Nested transforms aggregate writes, but only their leaves select clocks.
		if (op.binding == Binding::Invalid) {
			return op.writes;
		}
		for (auto i = node + 1; i < line.operations.size() && line.operations[i].transform >= node; ++i) {
			auto const& child = line.operations[i];
			if (child.definition != nullptr && child.definition->shape == Shape::Transform && child.binding != Binding::Invalid) {
				continue;
			}
			if (UsesMotionClock(line, child) || !StaticTransformWrite(*line.tree, child, line.target)) {
				fields |= child.writes;
			}
		}
	}
	else if (op.transform && !StaticTransformWrite(*line.tree, op, line.target)) {
		return op.writes;
	}
	bool const mask_motion = line.vector_clip && line.vector_motion && (line.vector_motion == node || line.vector_clip == node) &&
		line.operations[*line.vector_motion].parameters.size() > 2;
	if (mask_motion || UsesMotionClock(line, op)) {
		return op.writes;
	}
	if (line.timed_clip) {
		fields |= op.writes & field::Clip;
	}
	return fields | (op.writes & (field::Fade | field::Karaoke));
}
}

bool Evaluation::FullyTransparent() const {
	// Mod can supply per-corner opacity. Fade uncertainty covers either the
	// whole line or a suffix, so the last run sees every applicable gap.
	if (target == Target::VSFilterMod || runs.empty() || (GapsAt(*this, runs.back()) & (field::Fade | field::Alpha))) return false;
	double amount = 0;
	if (fade && InScope(*this, runs.back(), operations[*fade], field::Fade)) {
		if (LateFade(*this)) return false;
		auto sample = FadeAt(*this, operations[*fade]);
		if (!sample.number) return false;
		amount = *sample.number;
	}
	for (auto const& run : runs) {
		for (auto const& channel : run.alpha) {
			if (channel.state != ValueState::Known || !channel.number) return false;
			if (*channel.number != 255 && (!amount || ComposeAlpha(*channel.number, amount) != 255)) return false;
		}
	}
	return true;
}

Impact Evaluation::Affected(size_t node) const {
	if (mode != EvaluateMode::Full) throw std::logic_error("missing_write_history");
	auto const& op = operations.at(node);
	auto name = op.definition ? op.definition->name : std::string_view{};
	Impact out{.reads = op.reads, .writes = op.writes, .relative_ms = relative_ms};
	Fields candidates = op.writes;
	if (target == Target::VSFilterMod && (op.writes & (field::Alpha | field::Colors))) candidates |= field::Gradients;
	if (name == "r" && target == Target::Libass) candidates |= field::Alignment;
	out.state = BindingState(op.binding);
	if (target == Target::Unspecified) out.state = ValueState::MissingContext;
	Fields script_gaps = 0;
	for (auto const& [mask, gap] : line_gaps) {
		if (gap.script_dependent) {
			script_gaps |= mask;
		}
	}
	auto const timed_fields = TimedFields(*this, op);
	out.time_dependent = timed_fields != 0;
	bool missing_duration = fade == node && !duration_ms && FadeAt(*this, op).reason == "missing_time";
	for (auto const& run : runs) {
		auto add = [&](Fields key, ValueState state, std::string_view reason, bool timed, bool script_dependent) {
			if (state != ValueState::Known && out.state == ValueState::Known) out.state = state;
			// Mod can interpret the X coordinate as a motion type. A timestamp
			// cannot determine that projection, but the same tag's depth stays static.
			bool unresolved_projection = key == field::Position && placement && (operations[*placement].writes & field::Depth) && (op.writes & field::Depth);
			// A timestamp cannot resolve a script dispatch the reader never executes.
			bool const unresolved = unresolved_projection || script_dependent || (key == field::Position && effect.Active());
			timed |= (timed_fields & key) != 0;
			out.time_dependent |= timed || unresolved;
			auto sampled = key == field::Jitter ? video_ms.has_value() : relative_ms.has_value();
			auto coverage = Coverage::Unresolved;
			if (!unresolved) {
				if (!timed) coverage = Coverage::Static;
				else if (sampled && !missing_duration && reason != "missing_time" && reason != "missing_resolution") coverage = Coverage::Point;
			}
			auto& range = out.ranges.emplace_back(run.text, key, state, reason, coverage);
			if (key == field::Karaoke && state == ValueState::Known) {
				range.start_cs = run.cursor.karaoke_start;
				range.end_cs = run.cursor.karaoke_end;
			}
		};
		// A previous input can disappear at the end of an animation. An empty
		// point result then says nothing about earlier times.
		if (run.text.start >= op.consumed.End() && (run.timed & out.writes)) out.time_dependent = true;
		auto uncertain = GapsAt(*this, run);
		Fields gaps = uncertain & candidates;
		while (gaps) {
			auto key = Fields{1} << std::countr_zero(gaps);
			auto gap = Gap(*this, key);
			if (InScope(*this, run, op, key)) {
				add(key, gap.state, gap.reason, false, (script_gaps & key) != 0);
			}
			gaps &= gaps - 1;
		}
		if (target == Target::Unspecified) continue;
		EachFact(*this, run, candidates & ~uncertain, [&](Property const& p, Fields key) {
			bool hit = false;
			Inputs(*this, p, [&](size_t input) { hit |= input == node; });
			auto const& c = run.cursor;
			if (key == field::Karaoke && c.karaoke_first && node >= *c.karaoke_first && node <= *c.karaoke_source) hit = true;
			if (hit && key == field::Jitter && p.number == 1 && !video_ms) {
				add(key, ValueState::MissingContext, "missing_video_time", true, p.script_dependent);
			}
			else if (hit) {
				add(key, p.state, p.reason, (run.timed & key) != 0, p.script_dependent);
			}
		});
	}
	if (damage && out.ranges.empty() && out.state == ValueState::Known) out.state = ValueState::Invalid;
	return out;
}

std::optional<Explanation> Evaluation::Explain(size_t byte, Fields field) const {
	if (!field || (field & (field - 1)) || !(field & field::All)) throw std::invalid_argument("expected_single_field");
	if (mode != EvaluateMode::Full) throw std::logic_error("missing_write_history");
	auto it = std::ranges::upper_bound(runs, byte, {}, [](Run const& run) { return run.text.start; });
	if (it != runs.begin()) {
		auto const& run = *std::prev(it);
		if (byte >= run.text.End()) return {};
		Explanation result{.text = run.text};
		Property& value = result.value;
		if (field == field::Position) result.position = position;
		if ((field & field::ModStyle) && target != Target::VSFilterMod && target != Target::Unspecified) {
			value = {.reason = "unsupported_field", .state = ValueState::Unsupported};
			return result;
		}
		result.unit = FieldDefinition(field).unit;
		if (GapsAt(*this, run) & field) {
			value = Gap(*this, field);
			for (auto const& op : operations | std::views::reverse)
				if (InScope(*this, run, op, field)) result.inputs.push_back(op.node);
			return result;
		}
		value = {.reason = "unoccupied", .state = ValueState::Known};
		EachFact(*this, run, field, [&](Property const& p, Fields) {
			// A known vector mask cannot resolve a rectangle with missing timing.
			if (value.state == ValueState::Known) value = p;
			Inputs(*this, p, [&](size_t node) { result.inputs.push_back(node); });
		});
		if (field == field::Font) result.value.family = run.font.family;
		if (field == field::Wrap && result.value.number && run.cursor.drawing.number == 0)
			result.decoded_text = DecodeText(tree->Slice(run.text), target, static_cast<int>(*result.value.number));
		if ((field & field::Images) && result.value.number == 1)
			result.texture = std::get<Texture>(samples.at({result.value.source.value(), field}));
		if ((field & field::Gradients) && result.value.number == 1)
			result.gradient = std::get<Gradient>(samples.at({result.value.source.value(), field}));
		if (field == field::Distort && result.value.number == 1)
			result.distortion = std::get<Distortion>(samples.at({result.value.source.value(), field}));
		if (field == field::Jitter && result.value.number == 1)
			result.jitter = std::get<Jitter>(samples.at({result.value.source.value(), field}));
		if (field == field::Blur && result.value.reason == "axis_specific_blur") {
			result.inputs.clear();
			EachProperty(run, field::BlurAxes, [&](Property const& axis, Fields) {
				Inputs(*this, axis, [&](size_t node) { result.inputs.push_back(node); });
			});
		}
		if (field == field::Karaoke) {
			auto const& c = run.cursor;
			result.start_cs = c.karaoke_start;
			result.end_cs = c.karaoke_end;
			if (c.karaoke_first)
				for (size_t i = *c.karaoke_first; i < *c.karaoke_source; ++i)
					if (operations[i].writes & field::Karaoke) result.inputs.push_back(i);
		}
		NormalizeInputs(result.inputs);
		return result;
	}
	return {};
}

std::optional<Explanation> Evaluation::Sample(size_t byte, Fields key) const {
	auto result = Explain(byte, key);
	if (result && result->jitter) {
		if (video_ms) result->jitter_offset = result->jitter->Offset(*video_ms);
		else result->value = {Property{.source = result->value.source, .reason = "missing_video_time", .state = ValueState::MissingContext}};
	}
	if (!result || !(key & (field::Karaoke | field::Fade | field::Alpha))) return result;
	Property& value = result->value;
	auto fail = [&](ValueState state, std::string_view reason) {
		value.number.reset();
		value.state = state;
		value.reason = reason;
		return std::move(result);
	};
	if (key == field::Karaoke) {
		result->unit = "fraction";
		if (value.state != ValueState::Known) return result;
		if (!value.source || operations[*value.source].definition->name == "kt")
			return fail(ValueState::Unsupported, "no_syllable");
		auto mode = operations[*value.source].definition->name;
		if (!relative_ms) return fail(ValueState::MissingContext, "missing_time");
		double start = std::round(*result->start_cs * 10), end = std::round(*result->end_cs * 10);
		if (start < 0 || end < start || end > INT32_MAX)
			return fail(ValueState::Unsupported, "karaoke_range");
		value.reason = mode;
		if (*relative_ms < start) value.number = 0;
		else if (*relative_ms >= end || !IsKaraokeSweep(mode)) value.number = 1;
		else value.number = (*relative_ms - start) / (end - start);
		return result;
	}
	if (key & field::Alpha) {
		auto fade_sample = Sample(byte, field::Fade).value();
		if (fade_sample.inputs.empty() && fade_sample.value.state == ValueState::Known) return result;
		result->inputs.insert(result->inputs.end(), fade_sample.inputs.begin(), fade_sample.inputs.end());
		NormalizeInputs(result->inputs);
		if (value.state != ValueState::Known) return result;
		if (!fade_sample.value.number) return fail(fade_sample.value.state, fade_sample.value.reason);
		value.number = ComposeAlpha(*value.number, *fade_sample.value.number);
		if (!value.number) return fail(ValueState::Invalid, "invalid_channel");
		value.reason = "faded_alpha";
		return result;
	}
	result->unit = "byte";
	if (value.state != ValueState::Known) return result;
	if (!value.source) {
		value.number = 0;
		return result;
	}
	auto source = *value.source;
	value = FadeAt(*this, operations[source]);
	value.source = source;
	return result;
}

// VSFilter recognizes markup even when an HTML comment spans ASS blocks.
// Its scope cannot be proven by inspecting the override tags alone.
bool HasUnmodeledMarkup(Target target, std::string_view source) {
	// The tree counts backslash parity. libass can still display the entire
	// apparent override literally after a pair of backslashes.
	if (target == Target::Libass) return source.find(R"(\\{)") != source.npos;
	if (target != Target::VSFilter) return false;
	// xy can execute a block even where the syntax tree sees an escaped brace.
	if (source.find("\\{") != source.npos) return true;
	auto open = source.find('<');
	return open != source.npos && source.find('>', open + 1) != source.npos;
}
}