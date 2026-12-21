#include "geometry_source.h"
#include "command_scan.h"
#include "semantics.h"

#include <libaegisub/ass/text.h>

#include <algorithm>
#include <cmath>
#include <limits>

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

// A nested delimiter can make the mutable parser read a different name
// from the target scanner. Keep that dependency until both readers agree.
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
	// Perspective canonicalizes the effective scalar before parsing it as a
	// mutable tag. That second read can expose a nested style name.
	if (name.starts_with('(')) {
		auto const canonical = EditorArguments(std::string("r") + std::string(name), *Lookup("r"));
		if (!canonical.empty() && !canonical.front().empty()) {
			visit(canonical.front());
		}
	}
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
	auto const tree = ParseDialogueText(std::string(text));
	VisitBoundResets(tree, Target::Libass, visit);
	VisitBoundResets(tree, Target::VSFilter, visit);
	while (!text.empty()) {
		auto const [kind, body] = TakeSourceBlock(text);
		if (kind != BlockKind::Override) {
			continue;
		}
		// Count the outer block as the first level, as in LinePlacement.
		ScanGeometry(body, [&](RawTag const& tag, Nesting) {
			VisitResetSpellings(tag, visit);
		}, 1);
	}
}

AttachmentScan ScanAttachments(std::string_view text, std::function<void(GeometryAttachment const&)> const& visit) {
	AttachmentScan result;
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
