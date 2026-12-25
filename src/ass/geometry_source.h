#pragma once

#include "binder.h"

#include <array>
#include <functional>
#include <string>
#include <utility>

namespace aegisub::ass {
struct RawTag;
struct Evaluation;
struct Run;

// Compatibility input for geometry measurement only. A missing scalar slot
// and an explicit empty reset have different effects. BindPose owns edits.
struct GeometryCommand {
	TagDefinition const *definition;
	std::optional<std::string> argument;
	std::optional<std::pair<std::string, std::string>> times;
	std::vector<GeometryCommand> modifiers;
	Fields animated = 0;
};
struct GeometryPreview {
	std::vector<GeometryCommand> commands;
	bool recovered_geometry = false;
	bool recovered_layout = false;

	void VisitResets(std::function<void(std::string const&)> const& visit) const;
};
[[nodiscard]] GeometryPreview ReadGeometryPreview(std::string_view body);

struct GeometryIssue {
	Target target;
	Fields fields;
	TextSpan span;
	std::string_view reason;
	std::string command; // Diagnostics can outlive the source snapshot.
	[[nodiscard]] std::string Describe() const;
};

// Compare only requested run properties. A sample with a clock describes that
// instant alone. Without one, a timed field cannot prove uniform geometry.
[[nodiscard]] std::optional<GeometryIssue> GeometryRunConflict(Evaluation const& line, Fields fields, Run const *reference = nullptr);

// A write site is useful only if both target views consume the same bytes.
// Resets remain in the source and delimit the lifetime of inserted run tags.
struct PoseSource {
	Snapshot tree;
	Fields fields;
	struct Site {
		TextSpan span;
		Fields writes;
		bool replay = false;
		bool operator==(Site const&) const = default;
	};
	std::vector<Site> sites;
	std::optional<GeometryIssue> issue;
	Fields animated = 0;
	bool move = false;
	bool named_reset = false;
};
[[nodiscard]] bool ExactGeometryCommand(SyntaxTree const& tree, Operation const& op, Target target);
[[nodiscard]] PoseSource BindPose(Snapshot const& tree, Fields fields, Fields layout = 0);

enum class AttachmentIssue : std::uint8_t { None, EscapedBlock, Malformed, DepthLimit };

// Argument ranges borrow the input for the duration of the visit.
struct GeometryAttachment {
	std::string_view arguments;
	bool origin = false;
	bool rectangle = false;
	bool animated = false;
	bool exact = false;
	int scale = 1;
	std::array<double, 4> coordinates{};
	std::string_view shape;
	AttachmentIssue issue = AttachmentIssue::None;
};

// Omitting the visitor only classifies the authored channels, including
// malformed attachments. A depth limit leaves the nested channels unknown.
struct AttachmentScan {
	Fields fields = 0;
	bool depth_limit = false;
};
AttachmentScan ScanAttachments(std::string_view text, std::function<void(GeometryAttachment const&)> const& visit = {});

// Named resets reachable by geometry readers, including inside transforms.
// Names are borrowed only during the call. Bare resets use the event style.
void VisitGeometryResets(std::string_view text, std::function<void(std::string_view)> const& visit);

struct ShearSource {
	Fields axes = 0;
	bool outside_initial = false;
	bool reset_after_axis = false;
	bool repeated = false;
	bool animated = false;
	bool noncanonical = false;
	bool float_overflow = false;
};

// Authored geometry can be ambiguous even when a renderer recovers a value.
// Feed override bodies and nonempty text/drawing runs in source order.
struct GeometrySource {
	enum class PoseChange { None,
							Reset,
							CombinedScale,
							BetweenRuns,
							RepeatedAxis,
							LeadingReset };
	PoseChange last_change = PoseChange::None;
	std::optional<int> alignment;
	bool repeated_alignment = false;
	bool has_reset = false;
	bool has_position = false;
	bool has_move = false;
	bool malformed_position = false;
	bool noncanonical = false;
	bool animated = false;

	void Content();
	void Observe(RawTag const& tag, bool nested);

	private:
	Fields leading_axes = 0;
	bool has_content = false;
	bool pending_change = false;

	bool ObserveAlignment(RawTag const& tag, bool nested);
	void ObservePose(RawTag const& tag, TagDefinition const& def, bool nested);
};

// Initial means the first source block, even if a comment precedes an override.
void ReadGeometryBlock(std::string_view body, bool initial, ShearSource& shear, GeometrySource *linked = nullptr);
}
