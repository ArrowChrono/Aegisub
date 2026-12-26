#include "binder.h"
#include "command_scan.h"
#include "font_geometry.h"
#include <libaegisub/ass/text.h>
#include "../ass_compat.h"
#include <libaegisub/string_utils.h>
#include <algorithm>
#include <stdexcept>

namespace aegisub::ass {
std::vector<Target> LanguageTargets::Models() const {
	std::vector<Target> targets;
	if (libass) targets.push_back(Target::Libass);
	if (vsfilter) targets.push_back(Target::VSFilter);
	if (mod) targets.push_back(Target::VSFilterMod);
	if (targets.empty()) targets.push_back(Target::Unspecified);
	return targets;
}

namespace {
// STS trims the row end before comparing the shorter prefix. At this
// stage pinterf's TryNextStr skips only spaces, while Mod also skips tabs.
bool ClearsFileEffect(Target target, std::string_view effect, std::string_view text) {
	auto const padding = target == Target::VSFilter ? effect.find_first_not_of(' ') : CommandPadding(effect);
	effect.remove_prefix(std::min(padding, effect.size()));
	std::string serialized;
	if (text.find_first_of("\r\n") != std::string_view::npos) {
		AssCompat::AppendDialogueText(serialized, text);
		text = serialized;
	}
	text = text.substr(0, text.find_last_not_of(" \t") + 1);
	return effect.starts_with(text) || text.starts_with(effect);
}

// libass counts semicolons and uses atoi even on empty slots. VSFilter's
// scanf requires consecutive integer conversions with literal separators.
EventEffect ReadEffectArguments(EventEffect::Kind kind, std::string_view args, bool libass) {
	using Status = EventEffect::Status;
	EventEffect result{.kind = kind, .status = Status::Active};
	int const required = kind == EventEffect::Kind::Banner ? 1 : 3;
	for (int count = 1; count <= required; ++count) {
		auto const end = args.find(';');
		auto arg = args.substr(0, end);
		arg.remove_prefix(CommandPadding(arg));
		if (arg.starts_with('+') || arg.starts_with('-')) {
			arg.remove_prefix(1);
		}
		auto const tail = arg.find_first_not_of("0123456789");
		if (arg.empty() || tail == 0) {
			if (!libass) {
				return {.kind = kind, .status = Status::Invalid};
			}
			result.status = Status::Recovered;
		}
		if (end == std::string_view::npos || (!libass && tail != std::string_view::npos)) {
			if (count < required) {
				result.status = Status::Invalid;
			}
			break;
		}
		args.remove_prefix(end + 1);
		if (kind == EventEffect::Kind::Banner) {
			result.left_to_right = ParseTagIntegerPrefix(args).value_or(0) != 0;
		}
	}
	return result;
}
}

EventEffect BindEffect(Target target, EventInput input, std::string_view effect, std::string_view text) {
	using Kind = EventEffect::Kind;
	if (target == Target::Unspecified || effect.empty()) {
		return {};
	}
	bool const libass = target == Target::Libass;
	std::string serialized;
	if (input != EventInput::Direct && effect.find(',') != std::string_view::npos) {
		AssCompat::AppendDialogueField(serialized, effect);
		effect = serialized;
	}
	auto const original = effect;
	if (!libass || input != EventInput::Direct) {
		effect.remove_prefix(CommandPadding(effect));
	}
	auto const separator = effect.find(';');
	auto const name = effect.substr(0, separator);
	auto matches = [&](std::string_view expected) {
		return separator != std::string_view::npos && (libass ? name == expected : agi::util::strings::iequals(name, expected));
	};
	Kind kind;
	if (matches("Banner")) {
		kind = Kind::Banner;
	}
	else if (matches("Scroll up")) {
		kind = Kind::ScrollUp;
	}
	else if (matches("Scroll down")) {
		kind = Kind::ScrollDown;
	}
	else {
		return {.kind = Kind::Metadata};
	}
	// A serialized {=id...} prefix cannot match any scrolling command. Only
	// unprefixed file rows need to compare against this version of Text.
	if (!libass && input == EventInput::AssFile && ClearsFileEffect(target, original, text)) {
		return {.kind = kind, .status = EventEffect::Status::Cleared};
	}
	return ReadEffectArguments(kind, effect.substr(separator + 1), libass);
}

// The CST preserves string arguments literally. Standard readers stop at
// the first close, while Mod balances the list. A block end also terminates it.
std::optional<std::string_view> ReadResetName(std::string_view command, Target target) {
	command.remove_prefix(CommandPadding(command));
	if (!command.starts_with('r') || (target == Target::VSFilterMod && command.starts_with("rnd"))) {
		return {};
	}
	auto const open = command.find('(');
	auto const suffix = ResetArgument(command.substr(0, open));
	if (!suffix || open == std::string_view::npos) {
		return suffix;
	}
	auto const region = command.substr(open + 1);
	auto const boundary = target == Target::VSFilterMod ? ArgumentBoundary::Balanced : ArgumentBoundary::FirstClose;
	auto const close = FindArgumentClose(region, 0, boundary);
	return ScalarArgument(*suffix, region.substr(0, close));
}

namespace {
TextSpan Range(SyntaxTree const& tree, std::string_view value) {
	return {.start = static_cast<size_t>(value.data() - tree.Source().data()), .length = value.size()};
}
// Keep strict syntax errors on writable scalars. The renderer can still
// recover a value without authorizing a rewrite of the malformed source.
void BindNumericArgument(SyntaxTree const& tree, Operation& op, std::string_view raw) {
	using namespace field;
	constexpr Fields numeric = Border | Blur | NumericFontFields | Scale | Spacing |
		RotateX | RotateY | RotateZ | ShearX | ShearY | Edge | Shadow | Drawing | Baseline | Wrap;
	auto const& def = *op.definition;
	if ((def.shape != Shape::Decimal && def.shape != Shape::Scalar) || (def.writes & numeric) == 0 || def.writes == Scale) {
		return;
	}
	auto const argument = agi::ass::NumericListArgument(raw);
	if (!argument) {
		return;
	}
	op.argument = Range(tree, *argument);
	if (op.binding == Binding::Exact) {
		op.binding = Binding::Compatible;
	}
}

void BindInline(SyntaxTree const& tree, Operation& op, Target target) {
	using agi::util::strings::iequals;
	op.binding = Binding::Ignored;
	if (target != Target::VSFilter && target != Target::VSFilterMod) return;
	auto body = tree.Slice(op.consumed).substr(1, op.consumed.length - 2);
	if (body.starts_with("!--")) {
		op.binding = Binding::Exact;
		return;
	}
	bool closing = body.starts_with('/');
	auto first = body.find_first_not_of(" /");
	if (first == body.npos) return;
	body = body.substr(first, body.find_last_not_of(" /") + 1 - first);
	auto name = body.substr(0, body.find(' '));
	if (iequals(name, "b") || iequals(name, "strong")) op.definition = Lookup("b");
	else if (iequals(name, "i") || iequals(name, "em")) op.definition = Lookup("i");
	else if (iequals(name, "u")) op.definition = Lookup("u");
	else if (iequals(name, "s") || iequals(name, "strike") || iequals(name, "del")) op.definition = Lookup("s");
	else if (iequals(name, "font") || iequals(name, "k")) {
		auto rest = body.substr(name.size());
		while (!rest.empty()) {
			auto eq = rest.find('=');
			if (!eq || eq == rest.npos) break;
			auto key = rest.substr(0, eq);
			auto begin = rest.find_first_not_of(" \t", eq + 1);
			if (begin == rest.npos) break;
			rest.remove_prefix(begin);
			bool quoted = rest.starts_with('"');
			if (quoted) rest.remove_prefix(1);
			auto value = rest.substr(0, rest.find(quoted ? '"' : ' '));
			auto trim = [](std::string_view s) {
				auto i = s.find_first_not_of(" \t");
				return i == s.npos ? s.substr(0, 0) : s.substr(i, s.find_last_not_of(" \t") + 1 - i);
			};
			op.parameters.push_back(Range(tree, trim(key)));
			op.parameters.push_back(Range(tree, trim(value)));
			if (value.size() == rest.size()) break;
			rest.remove_prefix(value.size() + 1);
		}
		if (iequals(name, "k")) {
			if (op.parameters.size() != 2 || !iequals(tree.Slice(op.parameters[0]), "t")) return;
			op.definition = Lookup("kf");
			op.argument = op.parameters[1];
		}
		else if (closing) op.writes = field::Font | field::Size | field::Colors;
	}
	else if (!iequals(name, "text")) return;
	if (op.definition) op.writes = op.definition->writes;
	op.binding = Binding::Exact;
}
}

bool ValidArity(TagDefinition const& def, size_t n, Target target) {
	auto name = def.name;
	if (name == "movevc" || (name == "org" && target == Target::VSFilterMod)) return n == 2 || n == 4 || n == 6;
	if (name == "pos" && target == Target::VSFilterMod) return n == 2 || n == 3;
	if (def.writes & field::Images) return n >= 1;
	if (name == "distort") return n >= 6;
	if (name == "jitter" || (def.writes & field::Gradients)) return n >= 4;
	if (name == "clip" || name == "iclip") return n == 1 || n == 2 || n == 4;
	if (def.motion_arguments != 0) return n == def.motion_arguments || n == def.motion_arguments + 2u;
	if (name == "fad" || name == "fade") return n == 2 || n == 7;
	if (name == "t") {
		return TransformArguments{.count = n}.Valid();
	}
	return n == 2;
}

void TextControls::Consume(std::string_view body, bool include_transforms) {
	if (body.find_first_of("pq") == std::string_view::npos) {
		return;
	}
	auto consume = [&](RawTag const& tag) {
		if (tag.name.starts_with('q')) {
			auto const raw = ScalarArgument(tag.name.substr(1), tag.args);
			auto const value = raw.find_first_not_of(" \t") == std::string_view::npos
				? script_wrap : ParseTagIntegerPrefix(raw).value_or(0);
			wrap = agi::ass::ResolveWrapMode(value, script_wrap);
		}
		else if (tag.name.starts_with('p') && RecognizeEditorPrefix(tag.name) == Lookup("p")) {
			auto const raw = ScalarArgument(tag.name.substr(1), tag.args);
			drawing = agi::ass::DrawingLevel(raw).value_or(0);
		}
	};
	if (include_transforms) {
		ScanStandardTags(body, consume, [](std::string_view) {});
	}
	else {
		// A nested clip must not expose the rest of a transform to static exports.
		ScanRawTags<ArgumentBoundary::Balanced>(body, consume);
	}
}

LinePlacement ReadSourcePlacement(std::string_view text) {
	LinePlacement placement;
	while (!text.empty()) {
		auto const [kind, body] = TakeSourceBlock(text);
		if (kind == BlockKind::Override) {
			placement.Consume(body);
		}
	}
	return placement;
}

void LinePlacement::Consume(std::string_view body) {
	bool const complete = ScanStandardTags(body, [&](RawTag const& tag) {
		if (!alignment && tag.name.starts_with('a')) {
			if (auto command = ReadAlignment(tag.Command())) {
				auto const value = command->Resolve();
				alignment = value.keypad;
				invalid_alignment = value.keypad == 0 && !command->argument.empty();
			}
		}
		bool const move = tag.name.starts_with("move");
		saw_move |= move;
		bool const org = tag.name.starts_with("org");
		if (!org && !move && !tag.name.starts_with("pos")) return;
		if (org ? origin.has_value() : start.has_value()) return;
		auto const args = SplitLibassArgs(tag.args);
		auto const *def = Lookup(tag.name.substr(0, move ? 4 : 3));
		if (!ValidArity(*def, args.size(), Target::Libass)) {
			invalid_arity = true;
			return;
		}
		auto coordinate = [&](size_t i) {
			double value = 0;
			// Rendering recovers zero. Strict geometry consumers still need the failure.
			if (!AssCompat::ParseFloat(args[i], value)) invalid_number = true;
			return value;
		};
		Point point{.x = coordinate(0), .y = coordinate(1)};
		if (org) {
			origin = point;
			return;
		}
		start = point;
		if (!move) return;
		motion = Motion{.end = {.x = coordinate(2), .y = coordinate(3)}};
		if (args.size() == 6) {
			auto const first = ParseTagIntegerPrefix(args[4]);
			auto const last = ParseTagIntegerPrefix(args[5]);
			if (!first || !last) invalid_number = true;
			motion->start_ms = first.value_or(0);
			motion->end_ms = last.value_or(0);
			if (motion->start_ms > motion->end_ms) std::swap(motion->start_ms, motion->end_ms);
		}
	}, [&](std::string_view rejected) { saw_move |= ContainsAuthoredMove(rejected); });
	depth_limit |= !complete;
}

LinePlacement::Point LinePlacement::At(double elapsed, double duration) const {
	auto const& from = start.value();
	if (!motion) return from;
	auto const progress = MotionProgress(elapsed, duration, motion->start_ms, motion->end_ms).value();
	if (progress == 0) return from;
	if (progress == 1) return motion->end;
	return {.x = from.x + (motion->end.x - from.x) * progress,
		.y = from.y + (motion->end.y - from.y) * progress};
}

std::optional<MotionWindow> ResolveMotionWindow(double start, double end, std::optional<double> duration) {
	if (start > end) {
		std::swap(start, end);
	}
	if (end <= 0) {
		if (!duration) {
			return {};
		}
		return MotionWindow{.start = 0, .end = *duration};
	}
	return MotionWindow{.start = start, .end = end};
}

std::optional<double> MotionProgress(double elapsed, std::optional<double> duration, double start, double end) {
	auto const window = ResolveMotionWindow(start, end, duration);
	if (!window) {
		return {};
	}
	if (elapsed <= window->start) {
		return 0.;
	}
	if (elapsed >= window->end) {
		return 1.;
	}
	return (elapsed - window->start) / (window->end - window->start);
}

Margins ResolveMargins(Margins line, Margins const& style) {
	for (size_t i = 0; i < line.size(); ++i) {
		if (line[i] == 0) line[i] = style[i];
	}
	return line;
}

LinePlacement::Point DefaultAnchor(double width, double height, int alignment, Margins const& margins) {
	double x = width - margins[1];
	if (alignment % 3 == 1) x = margins[0];
	else if (alignment % 3 == 2) x = (width + margins[0] - margins[1]) / 2;
	double y = margins[2];
	if (alignment <= 3) y = height - margins[2];
	else if (alignment <= 6) y = height / 2;
	return {.x = x, .y = y};
}

std::vector<ResetReference> ResetReferences(std::string_view text) {
	std::vector<ResetReference> result;
	for (size_t pos = 0; pos < text.size();) {
		auto [open, close] = agi::ass::NextBraceBlock(text, pos, agi::ass::BraceMode::Source);
		if (close == text.npos) {
			break;
		}
		pos = close + 1;
		CommandScan scan(CommandScan::Syntax::Parameters);
		bool damaged = false;
		for (size_t i = open + 1; i < close; ++i) {
			auto event = scan.Read(text[i]);
			if (event == CommandScan::Event::UnexpectedClose) {
				damaged = true;
			}
			if (text[i] != '\\') {
				continue;
			}
			auto tail = text.substr(i + 1, close - i - 1);
			auto argument = ResetArgument(tail.substr(0, tail.find('\\')));
			if (!argument) {
				continue;
			}
			auto start = static_cast<size_t>(argument->data() - text.data());
			bool uncertain = damaged || scan.Depth() != 0 || argument->find_first_of("(){}") != text.npos;
			result.push_back({.name = {.start = start, .length = argument->size()}, .uncertain = uncertain});
		}
	}
	return result;
}
// Publishing a shared font change requires an exact top-level reset for
// every possible dispatch, including backslashes outside complete blocks.
bool HasOnlyExactResets(SyntaxTree const& tree) {
	auto const& text = tree.Source();
	auto tag = tree.Tags().begin();
	for (auto pos = text.find('\\'); pos != text.npos; pos = text.find('\\', pos + 1)) {
		auto tail = std::string_view(text).substr(pos + 1);
		auto argument = ResetArgument(tail.substr(0, tail.find_first_of("\\}")));
		if (!argument) {
			continue;
		}
		while (tag != tree.Tags().end() && tag->span.start < pos) {
			++tag;
		}
		if (tag == tree.Tags().end() || tag->span.start != pos || tag->name.start != pos + 1 || tag->parent ||
			tree.Slice(tag->name) != "r" || tree.Slice(tag->argument) != *argument || argument->find_first_of("()") != std::string_view::npos) {
			return false;
		}
	}
	return true;
}
Snapshot TargetView(Snapshot const& tree, Target target) {
	if (!tree) {
		throw std::invalid_argument("missing_snapshot");
	}
	auto syntax = TextSyntax::Literal;
	auto const& source = tree->Source();
	if (target == Target::Libass && source.find(R"(\\{)") != std::string::npos) {
		syntax = TextSyntax::Libass;
	}
	if ((target == Target::VSFilter || target == Target::VSFilterMod) &&
		(source.find('<') != std::string::npos || source.find(R"(\{)") != std::string::npos)) {
		syntax = TextSyntax::VSFilter;
	}
	if (syntax == tree->text_syntax) {
		return tree;
	}
	return std::make_shared<SyntaxTree const>(source, syntax, tree->leaf_mode);
}

void VisitBoundResets(Snapshot const& tree, Target target, std::function<void(std::string_view)> const& visit) {
	auto const view = TargetView(tree, target);
	for (auto const& op : Bind(*view, target)) {
		if (!op.transform && op.definition != nullptr && op.definition->name == "r" && op.argument.length != 0) {
			visit(view->Slice(op.argument));
		}
	}
}

std::vector<Operation> Bind(SyntaxTree const& tree, Target target) {
	auto const& tags = tree.Tags();
	std::vector<Operation> ops;
	ops.reserve(tags.size());
	bool balanced = target == Target::VSFilterMod || target == Target::Unspecified;
	std::optional<size_t> mod_clock;
	for (size_t i = 0; i < tags.size(); ++i) {
		auto const& tag = tags[i];
		auto name = tree.Slice(tag.name);
		auto raw = tree.Slice(tag.argument);
		Operation op{.node = i, .consumed = tag.span, .argument = tag.argument, .transform = tag.parent, .definition = Lookup(name)};
		auto const kind = tree.Blocks()[tag.block].kind;
		if (kind == BlockKind::Text || kind == BlockKind::Drawing) {
			BindInline(tree, op, target);
			ops.push_back(std::move(op));
			continue;
		}
		auto command = tree.Slice({.start = tag.name.start, .length = tag.span.End() - tag.name.start});
		if (tag.name.start != tag.span.start + 1) {
			op.binding = Binding::Compatible;
		}
		if (target != Target::Unspecified && command.starts_with('a')) {
			if (auto alignment = ReadAlignment(command)) {
				op.definition = Lookup(alignment->name);
				op.argument = Range(tree, alignment->argument);
				if (name != alignment->name || op.argument != tag.argument || raw.find_first_not_of("0123456789") != raw.npos) {
					op.binding = Binding::Compatible;
				}
			}
		}
		if (target != Target::Unspecified && name == "fn" && (tag.parent || raw.find_first_of("()") != std::string_view::npos)) {
			// Nested and recovered families are readable but cannot be replaced as literals.
			op.binding = Binding::Compatible;
		}
		if (target != Target::Unspecified && command.starts_with('r')) {
			if (auto const reset = ReadResetName(command, target)) {
				op.definition = Lookup("r");
				op.argument = Range(tree, *reset);
				if (name != "r" || op.argument != tag.argument) {
					op.binding = Binding::Compatible;
				}
			}
		}
		if (!balanced && tag.parent && tag.span.start >= ops[*tag.parent].consumed.End()) {
			op.transform.reset();
			// The authored closing delimiter becomes part of the last static argument.
			// Numeric tags can still read their prefix. String tags consume the tail.
			if (op.definition && op.definition->shape == Shape::String) {
				auto end = tags[*tag.parent].span.End();
				auto tail = tree.Slice({.start = tag.span.End(), .length = end - tag.span.End()});
				auto extra = tail.substr(0, tail.find('\\')).size();
				op.consumed.length += extra;
				if (op.definition->name == "r") {
					op.argument = Range(tree, ReadResetName(tree.Slice({.start = tag.name.start, .length = op.consumed.End() - tag.name.start}), target).value());
				}
				else {
					op.argument.length += extra;
				}
			}
		}
		if (op.transform && (ops[*op.transform].binding == Binding::Ignored ||
			ops[*op.transform].parameters.size() > TransformArguments::max_slots)) {
			op.binding = Binding::Ignored;
			ops.push_back(std::move(op));
			continue;
		}
		if (op.definition == nullptr && (CombinedScaleReset(ScaleFields(name), target) || (target == Target::VSFilterMod && HasNumericScaleSuffix(name)))) {
			op.definition = Lookup("fsc");
			op.binding = Binding::Compatible;
			op.argument = Range(tree, command.substr(3));
		}
		if (target == Target::VSFilterMod && name.starts_with("rnd")) {
			auto prefix = name.substr(0, 4);
			if (Lookup(prefix) == nullptr) {
				prefix = name.substr(0, 3);
			}
			op.definition = Lookup(prefix);
			op.binding = Binding::Compatible;
			op.argument = Range(tree, command.substr(prefix.size()));
		}
		if (!balanced && (name.starts_with("moves3") || name == "moves4" || name == "mover" || name == "movevc")) {
			op.definition = Lookup("move");
			op.binding = Binding::Compatible;
		}
		if (!balanced && op.definition && (op.definition->writes & field::ModStyle)) {
			if (name != "frs" && name != "fshp" && name != "fsvp" && name != "blend") {
				op.binding = Binding::Ignored;
				ops.push_back(std::move(op));
				continue;
			}
			// The suffix starts with a letter, so the shorter numeric reader sees zero.
			std::string_view prefix = name == "blend" ? "b" : name == "frs" ? "fr" : "fs";
			op.definition = Lookup(prefix);
			op.argument = Range(tree, command.substr(prefix.size()));
			op.binding = Binding::Compatible;
		}
		// Retain the authored name in the CST. A longer registered prefix
		// (such as iclip, shad or fscx) takes priority over a shorter name.
		if (!op.definition && target != Target::Unspecified && !name.empty() &&
			(name.starts_with("fs") || std::string_view("biusq").find(name.front()) != std::string_view::npos) &&
			tree.Slice(tag.span).find_first_of("()") == std::string_view::npos) {
			auto length = name.starts_with("fs") ? 2u : 1u;
			auto longer = std::ranges::any_of(Definitions(), [&](auto const& def) { return def.name.size() > length && name.starts_with(def.name); });
			if (!longer) {
				op.definition = Lookup(name.substr(0, length));
				op.binding = Binding::Compatible;
				op.argument = Range(tree, command.substr(length));
			}
		}
		if (!op.definition) {
			op.binding = Binding::Unknown;
			// A competing prefix can consume a different operation. Keep the authored
			// name intact and invalidate only the fields that interpretation could write.
			if (name.starts_with("rnd")) {
				op.binding = Binding::Ambiguous;
				op.writes = field::Style | field::RandomAxes | field::RandomSeed;
			}
			else if (name.starts_with("moves")) {
				op.binding = Binding::Ambiguous;
				op.writes = field::Position;
			}
			else if (name.starts_with("fsc")) {
				op.binding = Binding::Ambiguous;
				op.writes = field::Scale;
			}
			else {
				for (auto const& def : Definitions())
					if (command.starts_with(def.name)) {
						op.writes |= def.writes;
						op.binding = Binding::Ambiguous;
					}
				if (command.find('\\') != command.npos) op.writes = field::All;
			}
		}
		else {
			auto const& def = *op.definition;
			name = def.name;
			op.writes = def.writes;
			if (target == Target::VSFilterMod) {
				if (name == "r") op.writes |= field::ModStyle;
				if (name == "blur") op.writes |= field::BlurAxes;
			}
			if (def.shape == Shape::String && target == Target::Libass) {
				auto argument = tree.Slice(op.argument);
				auto last = argument.find_last_not_of(" \t");
				op.argument.length = last == argument.npos ? 0 : last + 1;
			}
			if (def.shape == Shape::Function || def.shape == Shape::Transform) {
				auto open = raw.find('(');
				auto close = balanced ? raw.rfind(')') : raw.find(')');
				if (open == raw.npos || close == raw.npos || close <= open || raw.substr(0, open).find_first_not_of(" \t") != raw.npos) {
					op.binding = Binding::Invalid;
				}
				else {
					auto region = raw.substr(open + 1, close - open - 1);
					op.argument = Range(tree, region);
					op.consumed.length = tag.argument.start + close + 1 - tag.span.start;
					// Authored slots only hint at capacity. Empty slots and first-close recovery
					// can leave the target with far fewer arguments than the source.
					op.parameters.reserve(std::min<size_t>(tag.slots.size(), 8));
					VisitLibassArgs(region, [&](std::string_view part) { op.parameters.push_back(Range(tree, part)); });
					if (name == "lua") {
						// Even an empty call can match a global named lua before built-in dispatch.
						op.binding = Binding::Unsupported;
					}
					else if (!ValidArity(def, op.parameters.size(), target)) {
						if (name == "distort" || name == "jitter" || (def.writes & (field::Gradients | field::Images))) {
							op.binding = Binding::Ignored;
							op.writes = 0;
						}
						else op.binding = Binding::Invalid;
					}
					else if (op.parameters.size() != tag.slots.size() || op.consumed != tag.span)
						op.binding = Binding::Compatible;
					if (target == Target::VSFilterMod && name == "pos" && op.parameters.size() == 3) op.writes |= field::Depth;
					if (name == "t" && (i + 1 == tags.size() || tags[i + 1].parent != i)) op.binding = Binding::Invalid;
				}
				// Excess arguments reject the list without invalidating earlier properties.
				if (name == "t" && op.binding == Binding::Invalid && op.parameters.size() <= TransformArguments::max_slots) {
					op.writes = field::All;
				}
			}
			else {
				// Generic scalar commands have renderer-specific prefix and reset rules.
				// Strict source-edit validation must not override those bindings.
				if (def.shape != Shape::Scalar && tag.value.status == ValueStatus::Invalid) {
					op.binding = Binding::Invalid;
				}
				if (target != Target::Unspecified && !tag.slots.empty()) {
					BindNumericArgument(tree, op, raw);
				}
			}
			// Mod keeps one animation clock while recursively parsing a tag list.
			// Closing an inner transform does not restore the outer window.
			if (target == Target::VSFilterMod) {
				if (name == "t") {
					if (op.binding != Binding::Invalid) {
						mod_clock = i;
					}
				}
				else if (tag.parent && mod_clock) {
					op.transform = mod_clock;
				}
			}
			if (op.transform != tag.parent && op.binding == Binding::Exact) op.binding = Binding::Compatible;
			if (op.transform && def.transform == TransformMode::Unsupported) op.binding = Binding::Unsupported;
			auto const argument = tree.Slice(op.argument);
			if ((op.transform && def.transform == TransformMode::Interpolate) ||
				(name == "fs" && IsRelativeFontSize(argument.substr(CommandPadding(argument)))) ||
				(def.writes == field::Karaoke && name != "kt")) {
				op.reads = op.writes;
			}
		}
		ops.push_back(std::move(op));
	}
	// Aggregate only children actually consumed by the target, inside out.
	for (auto it = ops.rbegin(); it != ops.rend(); ++it) {
		if (!it->transform) continue;
		auto& parent = ops[*it->transform];
		parent.reads |= it->reads;
		parent.writes |= it->writes;
	}
	return ops;
}
}
