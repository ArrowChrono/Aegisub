#pragma once

#include "rewrite_policy.h"
#include <utility>

namespace aegisub::ass {
// Refuse anything outside the static, whole-line position subset.
struct PositionPreview {
	TextSpan effective, ignored;
	std::string keep, adopt;
	bool operator==(PositionPreview const&) const = default;
};
enum class PositionRefusal { Empty, Explain };
std::optional<PositionPreview> PreviewPositions(Snapshot const& tree, std::span<Context const> targets, size_t caret, PositionRefusal refusal = PositionRefusal::Empty);
std::optional<PositionPreview> PreviewPosition(Evaluation const& evaluation, size_t caret);
std::optional<PositionPreview> PreviewPosition(Snapshot const& tree, Context const& context, size_t caret);

struct TagHandle {
	Snapshot tree;
	size_t index;
};

struct TagQuery {
	std::optional<std::string_view> name;
	std::optional<size_t> block;
	std::optional<bool> nested = false;
	[[nodiscard]] bool Matches(SyntaxTree const& tree, Tag const& tag) const;
};
std::optional<TagHandle> FindTag(Snapshot const& tree, TagQuery const& query);

// The host owns this grant. Requests cannot choose their own range or property.
struct ScalarGrant {
	LineVersion version;
	TextSpan allowed;
	std::string name;
};
std::string PreviewScalar(ScalarGrant const& grant, LineVersion current, Snapshot const& live, TagHandle const& requested, double value);

enum class BorderIntent : std::uint8_t { Source, Both, Horizontal };
// Static whole-run edits only. The host owns the snapshot and all target contexts.
// Time sampling, deletion and approximate results are never authorized here.
struct BorderGrant {
	LineVersion version;
	Snapshot source;
	TextSpan allowed, text;
	BorderIntent intent;
	Fields protected_fields = field::All & ~field::Border;
	std::vector<Context> targets;
};
struct BorderPreview {
	Snapshot source, candidate;
	Run before, after;
};
BorderPreview PreviewBorder(BorderGrant const& grant, LineVersion current, Snapshot const& live, BorderIntent intent, double value);

// A byte selection covers the intersecting text runs for the entire event.
// Only the host may widen allowed to include preceding source arguments.
struct PropertyGrant {
	LineVersion version;
	Snapshot source;
	TextSpan allowed, text;
	std::string name;
	StaticAction action = StaticAction::Property;
	Fields protected_fields = field::All;
	std::vector<Context> targets;
	size_t budget = 64;
};
struct PropertyPreview {
	Snapshot candidate;
	std::vector<Evaluation> originals;
	std::vector<Target> position_class_changes;
};
PropertyPreview PreviewProperty(PropertyGrant const& grant, LineVersion current, Snapshot const& live, std::string_view argument);

// Four decimal inputs: start ms, end ms, acceleration and final blur.
Snapshot PreviewBlurTransform(PropertyGrant const& grant, LineVersion current, Snapshot const& live, std::string_view values);

enum class AssFadeEncoding {
	Fad,
	Fade,
	AlphaTransform
};

struct AssFadeUpdate {
	std::string text;
	AssFadeEncoding encoding = AssFadeEncoding::Fad;
};

// Whole-line grants always protect both standard renderers. Only the leading
// overall-alpha representation can be opted into, never individual channels.
struct FadeGrant {
	Snapshot source;
	LineVersion version{};
	int duration;
	bool leading_alpha = false;
};
AssFadeUpdate PreviewFullFade(FadeGrant const& grant, LineVersion current, Snapshot const& live, int fade_in_ms, int fade_out_ms);
Snapshot PreviewFade(FadeGrant const& grant, LineVersion current, Snapshot const& live, FadeEnvelope const& replacement);
Snapshot PreviewRemoveFade(FadeGrant const& grant, LineVersion current, Snapshot const& live);
std::pair<Snapshot, Snapshot> PreviewOutlineLayers(Snapshot const& source);

// Rebase only original event-relative commands, before inserting geometry.
class SourceAnimation {
	struct Command {
		enum class Kind : std::uint8_t { Fade,
										 Transform,
										 Move } kind;
		TextSpan span;
		std::array<std::int64_t, 7> values{};
		std::string animated;
		std::string acceleration = "1";
		std::array<std::string, 4> coordinates;
	};
	Snapshot source;
	std::vector<Command> tags;

	public:
	SourceAnimation(Snapshot snapshot, int duration);
	[[nodiscard]] std::string Rebase(int offset, bool keep_move) const;
};

struct BlurWindow {
	int start, end;
	double value;
};
// Whole-event authorization. Existing animation requires separate consent.
Snapshot PreviewBlurCurve(Snapshot const& source, int duration, double initial,
	std::span<BlurWindow const> windows, bool replace_animation);

struct SourceAnchor {
	Snapshot tree;
	TextSpan span;
	std::string_view kind;
};
std::vector<SourceAnchor> TextUnits(Snapshot const& tree);

struct BuiltTag {
	std::string raw;
	std::string_view name;
};
BuiltTag BuildTag(std::string_view name, std::span<double const> values, std::span<BuiltTag const> children = {});
BuiltTag BuildTextTag(std::string_view name, std::string_view argument);
std::string BuildOverride(std::span<BuiltTag const> tags);
enum class Placement : std::uint8_t { Before,
									  After,
									  Replace,
									  Append };

struct SourceParameter {
	TextSpan span;
	std::string_view role, unit, type;
	std::optional<double> value;
	ValueStatus status;
};
std::vector<SourceParameter> SourceParameters(SyntaxTree const& tree, Tag const& tag);

// A plan never mutates its source. Handles retain their own snapshot through GC.
class StructuredEdit {
	struct Change {
		size_t index;
		std::optional<double> number;
		std::string replacement;
		TextSpan digits;
		bool validate_scope = false;
	};
	Snapshot tree;
	struct Patch {
		TextSpan span;
		std::optional<size_t> anchor;
		std::vector<BuiltTag> tags;
		bool wrap;
		std::optional<std::string> argument;
	};
	std::vector<Patch> patches;
	[[nodiscard]] std::string ApplyPatches() const;
	std::vector<Change> changes;
	std::vector<std::pair<std::string, double>> additions;
	[[nodiscard]] Tag const& Check(TagHandle const& node) const;
	void RegisterScalar(TagHandle const& node, double value, bool validate_scope);

	public:
	explicit StructuredEdit(Snapshot source);
	void Write(TagHandle const& node, Placement where, std::vector<BuiltTag> tags);
	void Write(SourceAnchor const& anchor, Placement where, std::vector<BuiltTag> tags);
	void SetValue(TagHandle const& node, double value);
	void SetArgument(TagHandle const& node, size_t slot, double value);
	void Remove(TagHandle const& node);
	void Prepend(std::string_view name, double value);
	[[nodiscard]] std::string Apply() const;
};
}
