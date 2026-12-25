#pragma once
#include "syntax_tree.h"
#include <array>
#include <functional>

namespace aegisub::ass {
enum class Target : std::uint8_t { Unspecified, Libass, VSFilter, VSFilterMod };
enum class EventInput : std::uint8_t { Direct, AssFile, AssFileWithExtradata };
[[nodiscard]] constexpr EventInput FileInput(bool has_extradata) {
	return has_extradata ? EventInput::AssFileWithExtradata : EventInput::AssFile;
}
struct EventEffect {
	enum class Kind : std::uint8_t { None, Metadata, Banner, ScrollUp, ScrollDown };
	enum class Status : std::uint8_t { Inactive, Cleared, Invalid, Active, Recovered };
	Kind kind = Kind::None;
	Status status = Status::Inactive;
	bool left_to_right = false;
	[[nodiscard]] bool Recognized() const { return kind == Kind::Banner || kind == Kind::ScrollUp || kind == Kind::ScrollDown; }
	[[nodiscard]] bool Active() const { return status == Status::Active || status == Status::Recovered; }
	[[nodiscard]] bool OverridesX() const { return Active() && kind == Kind::Banner; }
	[[nodiscard]] bool OverridesY() const { return Active() && kind != Kind::Banner; }
};
// Bind the original field against this version of Text, before consuming inline tags.
[[nodiscard]] EventEffect BindEffect(Target target, EventInput input, std::string_view effect, std::string_view text);

// Both standard parsers try the axis prefixes before the combined reset.
[[nodiscard]] constexpr Fields ScaleFields(std::string_view command) {
	if (!command.starts_with("fsc")) {
		return 0;
	}
	if (command.starts_with("fscx")) {
		return field::ScaleX;
	}
	return command.starts_with("fscy") ? field::ScaleY : field::Scale;
}
[[nodiscard]] constexpr bool CombinedScaleReset(Fields fields, Target target) {
	return fields == field::Scale && (target == Target::Libass || target == Target::VSFilter);
}
[[nodiscard]] constexpr bool ImmediateScaleReset(Fields fields, std::string_view argument, Target target) {
	return CombinedScaleReset(fields, target) || ((fields & field::Scale) && argument.find_first_not_of(" \t") == std::string_view::npos);
}
// Canonical order is independent of subtitle playback and selection order.
struct LanguageTargets {
	bool libass = true, vsfilter = true, mod = false;
	[[nodiscard]] std::vector<Target> Models() const;
};

enum class Binding : std::uint8_t { Exact,
									Compatible,
									Unknown,
									Ambiguous,
									Invalid,
									Unsupported,
									Ignored };
struct Operation {
	size_t node;
	TextSpan consumed, argument;
	std::vector<TextSpan> parameters;
	std::optional<size_t> transform;
	TagDefinition const *definition = nullptr;
	Fields reads = 0, writes = 0;
	Binding binding = Binding::Exact;
	// Prepared only for repeated samples of a bound dialogue.
	std::optional<bool> complete_clip_path;
};

[[nodiscard]] bool ValidArity(TagDefinition const& def, size_t n, Target target);

// Static text consumers need the cursor even if no font can be resolved.
struct TextControls {
	int script_wrap = 0;
	int wrap = script_wrap;
	int drawing = 0;
	void Consume(std::string_view body, bool include_transforms);
};

// Legacy geometry tools preview the standard libass projection without a
// selected video provider. Slots persist across all override blocks of a row.
struct LinePlacement {
	struct Point {
		double x, y;
	};
	struct Motion {
		Point end;
		int start_ms = 0, end_ms = 0;
	};
	std::optional<Point> start, origin;
	std::optional<Motion> motion;
	std::optional<int> alignment;
	bool saw_move = false;
	bool invalid_number = false;
	bool invalid_arity = false;
	bool invalid_alignment = false;
	bool depth_limit = false;
	void Consume(std::string_view body);
	[[nodiscard]] Point At(double elapsed, double duration) const;
};
[[nodiscard]] LinePlacement ReadSourcePlacement(std::string_view text);
using Margins = std::array<int, 3>;
[[nodiscard]] Margins ResolveMargins(Margins line, Margins const& style);
[[nodiscard]] LinePlacement::Point DefaultAnchor(double width, double height, int alignment, Margins const& margins);
// A move swaps reversed endpoints. Equal endpoints still show the start
// position at the boundary. A transform never exchanges its endpoints.
struct MotionWindow {
	double start, end;
};
[[nodiscard]] std::optional<MotionWindow> ResolveMotionWindow(double start, double end, std::optional<double> duration);
[[nodiscard]] std::optional<double> MotionProgress(double elapsed, std::optional<double> duration, double start, double end);

// Borrow the effective name of a reset command without its backslash.
// A bare reset returns an empty view. Other commands have no reset name.
[[nodiscard]] std::optional<std::string_view> ReadResetName(std::string_view command, Target target);

// The style graph also records nested and malformed references for review.
struct ResetReference {
	TextSpan name;
	bool uncertain;
};
[[nodiscard]] std::vector<ResetReference> ResetReferences(std::string_view text);
[[nodiscard]] bool HasOnlyExactResets(SyntaxTree const& tree);

// Keep the authored tree for editing. Target-specific indices belong to this view.
[[nodiscard]] Snapshot TargetView(Snapshot const& tree, Target target);

// Names borrow the target view only for the duration of each callback.
void VisitBoundResets(Snapshot const& tree, Target target, std::function<void(std::string_view)> const& visit);

// Node and transform indices always refer to the supplied tree. There is one
// operation per source tag, even for unrecognized and uncertain operations.
std::vector<Operation> Bind(SyntaxTree const& tree, Target target);
}
