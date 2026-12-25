#include "geometry_source.h"
#include "command_scan.h"
#include "semantics.h"

#include <libaegisub/ass/text.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <ranges>
#include <utility>

namespace aegisub::ass {
void GeometrySource::Content() {
	// A trailing drawing-mode reset has no following run to affect.
	if (pending_change) {
		last_change = PoseChange::BetweenRuns;
		pending_change = false;
	}
	has_content = true;
}

namespace {
enum class Nesting : std::uint8_t { TopLevel, Transform, DepthLimit };

template<class Visit>
void ScanGeometry(std::string_view body, Visit const& visit, unsigned depth = 0) {
	ScanRawTags(body, [&](RawTag const& tag) {
		if (tag.name.starts_with('t') && tag.has_paren) {
			if (depth < 32) {
				ScanGeometry(tag.args, visit, depth + 1);
			}
			else {
				visit(tag, Nesting::DepthLimit);
			}
			return;
		}
		visit(tag, depth == 0 ? Nesting::TopLevel : Nesting::Transform);
	});
}

bool Balanced(std::string_view body) {
	CommandScan parentheses(CommandScan::Syntax::Parameters);
	for (char c : body) {
		if (parentheses.Read(c) == CommandScan::Event::UnexpectedClose) {
			return false;
		}
	}
	return parentheses.Depth() == 0;
}

// The target reader drops empty slots and accepts numeric prefixes. Neither
// recovery gives us an unambiguous list of coordinates to replace.
bool ParseGeometryAttachment(RawTag const& tag, GeometryAttachment& values) {
	auto args = SplitLibassArgs(tag.args);
	if (args.size() != 1 + static_cast<size_t>(std::ranges::count(tag.args, ','))) {
		return false;
	}
	values.rectangle = !values.origin && args.size() == 4;
	if (values.origin || values.rectangle) {
		if (values.origin && args.size() != 2) {
			return false;
		}
		for (size_t i = 0; i < args.size(); ++i) {
			auto const value = values.rectangle ? ParseIntegralClipEdge(args[i]) : ParseTagNumber(args[i]);
			if (!value || std::abs(*value) > std::numeric_limits<std::int32_t>::max()) {
				return false;
			}
			values.coordinates[i] = *value;
		}
		return true;
	}
	if (args.size() == 2) {
		auto scale = ParseVectorClipScale(args.front());
		if (!scale) {
			return false;
		}
		values.scale = *scale;
	}
	else if (args.size() != 1) {
		return false;
	}
	values.shape = args.back();
	return true;
}

void ObserveShear(ShearSource& source, RawTag const& tag, bool initial, bool nested) {
	if (!nested && tag.name.starts_with('r')) {
		source.outside_initial |= !initial;
		source.reset_after_axis |= source.axes != 0;
		return;
	}
	if (!tag.name.starts_with("fa")) {
		return;
	}
	auto const *def = RecognizeEditorPrefix(tag.name);
	if (def == nullptr || (def->writes != field::ShearX && def->writes != field::ShearY)) {
		return;
	}
	if (nested) {
		source.animated = true;
		return;
	}
	source.outside_initial |= !initial;
	source.repeated |= (source.axes & def->writes) != 0;
	source.axes |= def->writes;
	source.noncanonical |= tag.has_paren || tag.name.data() != tag.bytes.data() + 1;
	// The shear handle uses the renderer's numeric prefix, then stores a float.
	source.float_overflow |= !std::isfinite(static_cast<float>(ArgToDouble(tag.name.substr(def->name.size()))));
}

// Nested delimiters can expose a second style name in the editor projection.
// Capture and invalidation must agree on that spelling.
std::string PreviewReset(std::string_view name) {
	if (name.starts_with('(')) {
		auto slots = EditorArguments("r" + std::string(name), *Lookup("r"));
		if (!slots.empty()) return std::move(slots.front());
	}
	return std::string(name);
}

std::optional<std::string> EditorScalar(std::string_view command, TagDefinition const& def) {
	if (command == def.name) return std::string{};
	auto slots = EditorArguments(command, def);
	if (slots.empty() || slots.size() > std::numeric_limits<std::uint8_t>::digits) return {};
	return std::move(slots.front());
}

std::optional<std::string> PreviewScalar(RawTag const& tag, TagDefinition const& def, GeometryPreview& result, std::string_view *modifiers) {
	auto scalar = [modifiers](std::string_view value) {
		// Only a recovered scalar inside a transform can expose additional modifiers.
		if (modifiers) {
			auto const split = value.find_first_of("(\\");
			if (split != value.npos && value[split] == '\\') {
				*modifiers = value.substr(split);
				return value.substr(0, split);
			}
		}
		return value;
	};
	auto const command = tag.Command();
	auto const suffix = tag.name.substr(def.name.size());
	auto const writes = def.writes;
	if (writes == field::Style) {
		auto const name = ReadResetName(command, Target::Libass).value();
		result.recovered_geometry |= tag.has_paren && suffix.empty() && name.empty();
		return PreviewReset(scalar(name));
	}
	if (writes == field::Encoding) {
		auto const valid = tag.has_paren ? suffix.empty() && tag.bytes.ends_with(')') && ParseTagInteger(tag.args)
										   : suffix.empty() || ParseTagInteger(suffix);
		result.recovered_layout |= !valid;
	}
	else if (writes == field::Drawing) {
		if (auto level = agi::ass::ReadDrawingLevel(command.substr(1)); level && level->authored < 0) {
			result.recovered_layout = true;
			return "0";
		}
	}
	if (writes == field::Position || writes == field::Origin) {
		if (def.name != "move") result.recovered_geometry |= ExactPlacementArguments(command).empty();
		return {};
	}
	if (!tag.has_paren && IsPoseAxis(writes) && CommandPadding(suffix) != suffix.size())
		result.recovered_geometry |= writes == field::Scale || !ParseTagNumber(suffix);
	if (tag.has_paren && writes != field::Encoding) {
		bool const displaced = !suffix.empty() || tag.args.substr(CommandPadding(tag.args)).starts_with(',');
		bool const cursor = writes == field::Drawing || writes == field::Baseline || writes == field::Wrap;
		bool const font = IsNumericFontField(writes);
		if (IsPoseAxis(writes) || font || (cursor && displaced)) {
			auto const value = ScalarArgument(suffix, tag.args);
			result.recovered_layout |= cursor;
			result.recovered_geometry |= !cursor && (!font || displaced || (!value.empty() && !ParseTagNumber(value)));
			// Font requests must see the full spelling of a nested list.
			if (!font || writes == field::Underline || writes == field::Strike || value.find('(') == std::string_view::npos)
				return std::string(scalar(value));
		}
	}
	return EditorScalar(command, def);
}

GeometryPreview PreviewBlock(std::string_view body, unsigned depth, bool recovered_tail = false) {
	GeometryPreview result;
	ScanRawTags(body, [&](RawTag const& tag) {
		// Recovered tails use strict editor names, unlike directly authored transform commands.
		if (recovered_tail && tag.name.data() != tag.bytes.data() + 1) return;
		bool const transform = tag.has_paren && (recovered_tail ? tag.name == "t" : tag.name.starts_with('t'));
		auto const *def = transform ? Lookup("t") : RecognizeEditorPrefix(tag.name);
		if (!def) return;
		constexpr auto fields = PoseAxes | field::Spacing | field::Border | field::Shadow | field::Font |
			NumericFontFields | field::Drawing | field::Baseline | field::Wrap | field::Position | field::Origin | field::Alignment;
		if (!transform && !(def->writes & fields)) return;
		auto& command = result.commands.emplace_back(GeometryCommand{.definition = def});
		if (!transform) {
			if (recovered_tail) {
				command.argument = EditorScalar(tag.Command(), *def);
				return;
			}
			std::string_view modifiers;
			command.argument = PreviewScalar(tag, *def, result, depth ? &modifiers : nullptr);
			if (!modifiers.empty()) {
				auto tail = PreviewBlock(modifiers, depth, true);
				for (auto& modifier : tail.commands) result.commands.push_back(std::move(modifier));
			}
			return;
		}
		auto slots = EditorArgumentList(tag.Command().substr(tag.name.size()));
		TransformArguments const form{.count = slots.size()};
		if (!form.Valid() || slots.back().empty()) return;
		// At the limit inspect the immediate modifiers for geometry without
		// applying them. A deeper transform cannot establish a safe value.
		if (depth > 32) {
			command.animated = field::All;
			return;
		}
		if (form.HasTimes()) command.times.emplace(std::move(slots[0]), std::move(slots[1]));
		if (form.HasAcceleration()) command.argument = std::move(slots[form.count - 2]);
		command.modifiers = PreviewBlock(slots.back(), depth + 1, recovered_tail || depth == 32).commands;
		for (auto const& child : command.modifiers)
			command.animated |= child.definition->writes | child.animated;
		if (depth == 32) command.modifiers.clear();
	});
	return result;
}

void VisitResetSpellings(RawTag const& tag, std::function<void(std::string_view)> const& visit) {
	auto const reset = ReadResetName(tag.Command(), Target::Libass);
	if (!reset) {
		return;
	}
	auto const name = *reset;
	if (!name.empty()) {
		visit(name);
	}
	if (tag.args.find_first_of("(\\") == std::string_view::npos) {
		return;
	}
	auto const preview = PreviewReset(name);
	if (!preview.empty() && preview != name) visit(preview);
	auto command = std::string(tag.Command());
	if (!command.ends_with(')')) {
		command += ')';
	}
	auto const slots = EditorArguments(command, *Lookup("r"));
	if (!slots.empty()) {
		auto const legacy = ReadScalarArgument(slots.front());
		if (!legacy.empty() && legacy != name) {
			visit(legacy);
		}
	}
}
}

void GeometryPreview::VisitResets(std::function<void(std::string const&)> const& visit) const {
	auto walk = [&](auto const& self, auto const& tags) -> void {
		for (auto const& tag : tags) {
			if (tag.definition->writes == field::Style && tag.argument && !tag.argument->empty())
				visit(*tag.argument);
			if (!tag.modifiers.empty()) self(self, tag.modifiers);
		}
	};
	walk(walk, commands);
}

GeometryPreview ReadGeometryPreview(std::string_view body) {
	return PreviewBlock(body, 0);
}

std::string GeometryIssue::Describe() const {
	std::string message = target == Target::Libass ? "libass" : "VSFilter";
	if (!command.empty()) message += " " + command;
	return message + " at byte " + std::to_string(span.start) + ": " + std::string(reason);
}

std::optional<GeometryIssue> GeometryRunConflict(Evaluation const& line, Fields fields, Run const *reference) {
	if (line.runs.empty() || line.damage || (line.uncertain_line & fields))
		return GeometryIssue{.target = line.target, .fields = fields, .span = {.start = line.damage.value_or(0)}, .reason = "unresolved geometry"};
	if (!reference) reference = &line.runs.front();
	auto property = [](Run const& run, Fields key) -> Property const& {
		if (key == field::Drawing) return run.cursor.drawing;
		if (key == field::Baseline) return run.cursor.baseline;
		if (key == field::Wrap) return run.cursor.wrap;
		return run.At(key);
	};
	for (auto const& run : line.runs) {
		for (auto remaining = fields; remaining; remaining &= remaining - 1) {
			auto const key = Fields{1} << std::countr_zero(remaining);
			auto const& value = property(run, key);
			auto const& other = property(*reference, key);
			bool const known = value.state == ValueState::Known && (key == field::Font || (value.number && std::isfinite(*value.number)));
			if (known && (line.relative_ms || !(run.timed & key)) && other.state == value.state && other.number == value.number &&
				(key != field::Font || reference->font.family == run.font.family)) continue;
			auto const span = value.source ? line.tree->Tags()[*value.source].span : run.text;
			return GeometryIssue{.target = line.target, .fields = key, .span = span, .reason = known ? "inconsistent geometry" : value.reason};
		}
	}
	return {};
}

bool ExactGeometryCommand(SyntaxTree const& tree, Operation const& op, Target target) {
	auto const& tag = tree.Tags()[op.node];
	if (!op.definition || op.binding != Binding::Exact || op.consumed != tag.span || op.transform != tag.parent ||
		tree.Slice(tag.name) != op.definition->name || tag.name.start != tag.span.start + 1) return false;
	auto const raw = tree.Slice(tag.argument);
	if (op.definition->shape == Shape::Transform) {
		TransformArguments const form{.count = op.parameters.size()};
		if (tag.parent || !form.Valid() || !op.writes || (op.writes & ~PoseAxes)) return false;
		if (form.HasTimes() && (!ParseTagInteger(tree.Slice(op.parameters[0])) || !ParseTagInteger(tree.Slice(op.parameters[1])))) return false;
		return !form.HasAcceleration() || ParseTagDecimal(tree.Slice(op.parameters[form.count - 2])).value_or(0) > 0;
	}
	if (op.writes == field::Position || op.writes == field::Origin)
		return !ExactPlacementArguments(tree.Slice(tag.span).substr(1)).empty();
	if (op.writes == field::Alignment) {
		auto const alignment = ReadAlignment(tree.Slice(tag.span).substr(1));
		return alignment && !alignment->Resolve().invalid;
	}
	if (op.writes == field::Clip) return true; // The attachment reader checks the coordinate list and drawing grid.
	if (CommandPadding(raw) == raw.size()) return op.definition->empty == EmptyMeaning::Reset;
	if (op.writes == field::Scale) return false;
	if (IsNumericFontField(op.writes) && op.writes != field::Size) {
		auto const value = ParseTagInteger(raw);
		return value && FontSwitchState(target, op.writes, *value) == ValueState::Known;
	}
	if (op.writes == field::Drawing || op.writes == field::Wrap || op.writes == field::Baseline) {
		auto const value = ParseTagInteger(raw);
		return value && (op.writes != field::Drawing || *value >= 0);
	}
	return (IsPoseAxis(op.writes) || op.writes == field::Size ? ParseTagNumber(raw) : ParseTagDecimal(raw)).has_value();
}

PoseSource BindPose(Snapshot const& tree, Fields fields, Fields layout) {
	PoseSource result{.tree = tree, .fields = fields};
	// Report errors on the edited axes before motion and layout restrictions.
	// Keep the first source location within each group across both targets.
	auto priority = [fields](Fields affected, std::string_view name) {
		if (!(affected & fields)) return 0;
		return name == "move" ? 1 : 2;
	};
	for (auto const target : {Target::Libass, Target::VSFilter}) {
		auto const view = TargetView(tree, target);
		auto reject = [&](Fields affected, TextSpan span, std::string_view reason, std::string_view command = {}) {
			if (!result.issue || priority(affected, command) > priority(result.issue->fields, result.issue->command))
				result.issue = GeometryIssue{.target = target, .fields = affected, .span = span, .reason = reason, .command = std::string(command)};
		};
		for (auto const& block : view->Blocks()) {
			if (block.kind == BlockKind::Error) reject(fields, block.span, "damaged override block");
		}
		if (layout && HasUnmodeledMarkup(target, *view))
			reject(layout, {.length = view->Source().size()}, "ambiguous layout");
		std::vector<PoseSource::Site> sites;
		for (auto const& op : Bind(*view, target)) {
			auto const& tag = view->Tags()[op.node];
			auto const name = view->Slice(tag.name);
			if (name == "move" || (name == "t" && ContainsAuthoredMove(view->Slice(tag.argument)))) result.move = true;
			if (name == "t" || tag.parent || op.transform) {
				result.animated |= op.writes;
				continue;
			}
			if (name == "r") {
				result.named_reset |= op.argument.length != 0;
				if ((fields & field::Style) && !op.argument.length && view->Slice(tag.argument).starts_with('('))
					reject(fields & field::Style, tag.span, "empty reset list", name);
				if (fields & field::Style) sites.push_back({.span = tag.span, .writes = field::Style});
				continue;
			}
			auto const affected = op.writes & (fields | layout);
			if (!affected) continue;
			if (!ExactGeometryCommand(*view, op, target)) {
				reject(affected, tag.span, "inexact geometry command", name);
				continue;
			}
			if ((op.writes & fields) != 0) sites.push_back({.span = tag.span, .writes = op.writes});
		}
		if (target == Target::Libass) result.sites = std::move(sites);
		else if (result.sites != sites) {
			auto const [left, right] = std::ranges::mismatch(result.sites, sites);
			auto const& conflict = left != result.sites.end() ? *left : *right;
			reject(conflict.writes, conflict.span, "different source ranges");
		}
	}
	// Only the last reset before a visible run needs the new run attributes.
	auto block = tree->Blocks().rbegin();
	bool visible = false;
	for (auto& site : std::views::reverse(result.sites)) {
		if (site.writes != field::Style) continue;
		while (block != tree->Blocks().rend() && block->span.start >= site.span.End()) {
			visible |= block->kind == BlockKind::Text || block->kind == BlockKind::Drawing;
			++block;
		}
		site.replay = std::exchange(visible, false);
	}
	return result;
}

void VisitGeometryResets(std::string_view text, std::function<void(std::string_view)> const& visit) {
	// Snapshot capture runs on emitted lines too. Skip binding lines that
	// contain rotations or other r suffixes but no possible reset.
	auto pos = text.find('\\');
	while (pos != std::string_view::npos) {
		auto const tail = text.substr(pos + 1);
		if (ResetArgument(tail)) {
			break;
		}
		pos = text.find('\\', pos + 1);
	}
	if (pos == std::string_view::npos) {
		return;
	}
	// Similarity reads target views. Full geometry also previews nested resets
	// in the source projection, which never authorize a similarity rewrite.
	auto const tree = ParseDialogueText(std::string(text), LeafMode::Omit);
	VisitBoundResets(tree, Target::Libass, visit);
	VisitBoundResets(tree, Target::VSFilter, visit);
	while (!text.empty()) {
		auto const [kind, body] = TakeSourceBlock(text);
		if (kind != BlockKind::Override) {
			continue;
		}
		// A recovered scalar can expose modifiers absent from the raw tag tree.
		ReadGeometryPreview(body).VisitResets(visit);
		// Count the outer block as the first level, as in LinePlacement.
		ScanGeometry(body, [&](RawTag const& tag, Nesting) {
			VisitResetSpellings(tag, visit);
		}, 1);
	}
}

AttachmentScan ScanAttachments(std::string_view text, std::function<void(GeometryAttachment const&)> const& visit) {
	AttachmentScan result;
	std::optional<std::vector<TextSpan>> exact;
	auto bound = [&](std::string_view arguments) {
		if (!exact) {
			exact.emplace();
			auto const tree = ParseDialogueText(std::string(text), LeafMode::Omit);
			for (auto target : {Target::Libass, Target::VSFilter}) {
				auto const view = TargetView(tree, target);
				std::vector<TextSpan> ranges;
				for (auto const& op : Bind(*view, target)) {
					if (op.definition && (op.definition->writes == field::Clip || op.definition->writes == field::Origin) &&
						ExactGeometryCommand(*view, op, target)) ranges.push_back(op.argument);
				}
				if (target == Target::Libass) *exact = std::move(ranges);
				else if (*exact != ranges) exact->clear();
			}
		}
		TextSpan const span{.start = static_cast<size_t>(arguments.data() - text.data()), .length = arguments.size()};
		auto const it = std::ranges::lower_bound(*exact, span.start, {}, &TextSpan::start);
		return it != exact->end() && *it == span;
	};
	// Raw pairs expose escaped attachments that a source view can hide.
	for (size_t offset = 0;;) {
		auto const [open, close] = agi::ass::NextBraceBlock(text, offset, agi::ass::BraceMode::Raw);
		if (close == std::string_view::npos) {
			return result;
		}
		offset = close + 1;
		auto const body = text.substr(open + 1, close - open - 1);
		std::optional<bool> balanced;
		ScanGeometry(body, [&](RawTag const& raw, Nesting nesting) {
			if (nesting == Nesting::DepthLimit) {
				result.depth_limit = true;
				if (visit) {
					visit({.animated = true, .issue = AttachmentIssue::DepthLimit});
				}
				return;
			}
			auto const *def = RecognizeEditorPrefix(raw.name);
			if (def == nullptr) {
				return;
			}
			bool const attached = def->writes == field::Clip || def->writes == field::Origin;
			if (attached || IsPoseAxis(def->writes)) {
				result.fields |= def->writes;
			}
			if (!attached || !visit) {
				return;
			}
			GeometryAttachment attachment{.arguments = raw.args, .origin = def->writes == field::Origin, .animated = nesting == Nesting::Transform};
			// A target can consume the inner close as the end of a transform.
			if (!balanced.has_value()) {
				balanced = Balanced(body);
			}
			if (agi::ass::LibassEscapesOpening(text, open)) {
				attachment.issue = AttachmentIssue::EscapedBlock;
			}
			else if (!*balanced || !raw.has_paren || !ParseGeometryAttachment(raw, attachment)) {
				attachment.issue = AttachmentIssue::Malformed;
			}
			else attachment.exact = bound(raw.args);
			visit(attachment);
		});
	}
}

void ReadGeometryBlock(std::string_view body, bool initial, ShearSource& shear, GeometrySource *linked) {
	ScanGeometry(body, [&](RawTag const& tag, Nesting nesting) {
		if (nesting == Nesting::DepthLimit) {
			shear.animated = true;
			if (linked != nullptr) {
				linked->animated = true;
			}
			return;
		}
		bool const nested = nesting == Nesting::Transform;
		ObserveShear(shear, tag, initial, nested);
		if (linked != nullptr) {
			linked->Observe(tag, nested);
		}
	});
}

bool GeometrySource::ObserveAlignment(RawTag const& tag, bool nested) {
	auto const align = ReadAlignment(tag.Command());
	if (!align) {
		return false;
	}
	auto const value = align->Resolve();
	noncanonical |= value.invalid || tag.has_paren || align->argument.find_first_not_of("0123456789") != std::string_view::npos;
	if (!nested) {
		repeated_alignment |= alignment.has_value();
		alignment = alignment.value_or(value.keypad);
	}
	return true;
}

void GeometrySource::Observe(RawTag const& tag, bool nested) {
	auto const *def = RecognizeEditorPrefix(tag.name);
	if (def == nullptr) {
		return;
	}
	auto const name = def->name;
	auto const fields = def->writes;
	bool const pose = IsPoseAxis(fields);
	bool const reset = name == "r";
	if (fields == field::Position || fields == field::Origin) {
		noncanonical |= tag.name != name || tag.name.data() != tag.bytes.data() + 1;
	}
	if (fields == field::Alignment) {
		if (!ObserveAlignment(tag, nested)) {
			return;
		}
	}
	else if (!pose && !reset) {
		constexpr auto geometry = field::Size | field::Spacing | field::Position | field::Origin | field::Clip | field::Drawing | field::Baseline;
		if ((fields & geometry) == 0 || !NameIs(tag.name, name)) {
			return;
		}
	}
	noncanonical |= fields != field::Clip && tag.name.data() != tag.bytes.data() + 1;
	animated |= nested;
	if (!nested && fields == field::Position) {
		bool const exact = !ExactPlacementArguments(tag.Command()).empty();
		malformed_position |= !exact;
		has_position |= exact && name == "pos";
		has_move |= exact && name == "move";
	}
	if (has_content && fields != field::Clip && fields != field::Origin) {
		pending_change = true;
	}
	if (reset) {
		has_reset = true;
		if (has_content || nested) {
			last_change = PoseChange::Reset;
		}
		else {
			leading_axes |= fields;
			last_change = PoseChange::LeadingReset;
		}
	}
	else if (pose) {
		ObservePose(tag, *def, nested);
	}
}

void GeometrySource::ObservePose(RawTag const& tag, TagDefinition const& def, bool nested) {
	if (def.writes == field::Scale) {
		last_change = PoseChange::CombinedScale;
		return;
	}
	if (has_content || nested) {
		return;
	}
	noncanonical |= tag.has_paren || !ParseTagNumber(tag.name.substr(def.name.size()));
	if ((leading_axes & def.writes) != 0) {
		last_change = PoseChange::RepeatedAxis;
	}
	leading_axes |= def.writes;
}
}
