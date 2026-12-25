#pragma once

#include "binder.h"
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <variant>

namespace aegisub::ass {
template <typename T>
struct Attributes {
	T encoding, weight, italic, underline, strike, spacing, angle_x, angle_y, angle_z, shear_x, shear_y, edge, shadow_x, shadow_y;
	std::array<T, 4> colors{};
	bool operator==(Attributes const&) const = default;
};
struct StyleValues {
	std::optional<double> border, alignment, size, scale_x, scale_y;
	std::array<std::optional<double>, 4> alpha{};
	Attributes<std::optional<double>> attributes;
	std::string family;
	std::optional<int> border_style;
	[[nodiscard]] std::optional<double> Number(Fields key) const;
	bool operator==(StyleValues const&) const = default;
};
using Styles = std::map<std::string, StyleValues, std::less<>>;
enum class ValueState : std::uint8_t { Known,
									   MissingContext,
									   Unsupported,
									   Ambiguous,
									   Invalid };
// Classify an authored switch before applying any renderer fallback.
[[nodiscard]] ValueState FontSwitchState(Target target, Fields key, double value);

struct Context {
	Target target = Target::Unspecified;
	StyleValues event;
	Styles styles;
	std::set<std::string, std::less<>> unknown_styles;
	bool styles_complete = false;
	// Mod can dispatch a global before any built-in override. Do not load the file to resolve it.
	bool renderer_script = false;
	// Geometry verification opts into renderer placement. Queries retain script coordinates.
	bool project_position = false;
	std::optional<int> wrap;
	std::string effect;
	EventInput input = EventInput::Direct;
	std::optional<int> relative_ms, duration_ms, video_ms;
	int width = 0, height = 0;
	int play_width = 0, play_height = 0, layout_width = 0, layout_height = 0;
	// Optional render surface for target rules that scale timestamps or radii.
	int storage_width = 0, storage_height = 0;
	std::string scaled_border_and_shadow;
	// Explicit host observations only. Evaluation never opens a subtitle-supplied path.
	std::vector<std::pair<std::string, bool>> images;
	bool operator==(Context const&) const = default;
};

bool HasUnmodeledMarkup(Target target, std::string_view source);
inline bool HasUnmodeledMarkup(Target target, SyntaxTree const& tree) {
	return HasUnmodeledMarkup(target, tree.Source());
}

// Operation and write indices are local to one event. Never truncate into the empty slot.
class PropertyIndex {
	std::uint32_t index = UINT32_MAX;
public:
	PropertyIndex() = default;
	PropertyIndex(size_t value) {
		if (value >= UINT32_MAX) throw std::length_error("property_index");
		index = static_cast<std::uint32_t>(value);
	}
	explicit operator bool() const { return index != UINT32_MAX; }
	[[nodiscard]] size_t value() const {
		if (!*this) throw std::bad_optional_access();
		return index;
	}
	size_t operator*() const { return value(); }
	bool operator==(PropertyIndex const&) const = default;
};
struct Property {
	std::optional<double> number;
	PropertyIndex source;
	std::string_view reason = "missing_style";
	ValueState state = ValueState::MissingContext;
	// A later diagnostic can change the reason while retaining an opaque input.
	bool script_dependent = false;
	PropertyIndex history;
	bool operator==(Property const&) const = default;
};
// Runs share the string until the next font change. Detached explanations and
// hover writes keep their own reference even after the evaluation is gone.
class FontFamily {
	std::shared_ptr<std::string const> name;
public:
	FontFamily() = default;
	explicit FontFamily(std::string_view text) {
		if (!text.empty()) name = std::make_shared<std::string const>(text);
	}
	[[nodiscard]] std::string const& get() const {
		static std::string const empty;
		return name ? *name : empty;
	}
	operator std::string const&() const { return get(); }
	bool operator==(FontFamily const& other) const { return name == other.name || get() == other.get(); }
	bool operator==(std::string_view other) const { return get() == other; }
};
struct PropertyValue : Property {
	FontFamily family;
	bool operator==(PropertyValue const&) const = default;
};
struct Write {
	Fields field;
	size_t node;
	PropertyValue before;
	std::optional<double> value;
	bool reads_previous;
	std::optional<size_t> style_source;
	ValueState state;
	std::string_view reason;
	bool operator==(Write const&) const = default;
};
struct Cursor {
	Property drawing, baseline, wrap;
	std::optional<double> karaoke_start = 0, karaoke_end = 0;
	// The mode comes from karaoke_source. A relative step inherits an unresolved clock.
	std::string_view karaoke_reason = "karaoke";
	std::optional<size_t> karaoke_source;
	// Inclusive node bounds for cumulative karaoke inputs since the last kt.
	std::optional<size_t> karaoke_first;
	ValueState karaoke_state = ValueState::Known;
	bool karaoke_script_dependent = false;
	bool operator==(Cursor const&) const = default;
};
struct Run {
	TextSpan text;
	Fields timed = 0;
	Property x, y, font_size, blur, scale_x, scale_y;
	Attributes<Property> attributes;
	PropertyValue font;
	Cursor cursor;
	std::array<Property, 4> alpha;
	// Only Mod evaluations carry the additional properties, in field bit order.
	std::vector<Property> mod_style;
	[[nodiscard]] Property const& At(Fields key) const;
	[[nodiscard]] bool SameValue(Run const& other, Fields key) const {
		auto const& a = At(key);
		auto const& b = other.At(key);
		return a.state == b.state && a.number == b.number && (key != field::Font || font.family == other.font.family);
	}
	bool operator==(Run const&) const = default;
};
struct Anchor {
	double x, y;
	size_t source;
	bool operator==(Anchor const&) const = default;
};
// Both endpoints and the interpolated position are truncated in eighths of a
// storage pixel. Scales map script units to storage pixels on each axis.
[[nodiscard]] Anchor SampleVSFilterPosition(Anchor start, Anchor end, double progress, double scale_x, double scale_y);
struct ClipRectangle {
	std::array<double, 4> coordinates;
	bool inverse;
	size_t source;
	bool operator==(ClipRectangle const&) const = default;
};
struct ClipPath {
	TextSpan path;
	int scale;
	bool inverse;
	size_t source;
	std::optional<Anchor> offset; // Script units, independent of the path drawing scale.
	bool operator==(ClipPath const&) const = default;
};
enum class Coverage : std::uint8_t { Static, Point, Unresolved };
struct ImpactRange {
	TextSpan text;
	Fields field;
	ValueState state;
	std::string_view reason;
	Coverage coverage;
	std::optional<double> start_cs, end_cs;
	bool operator==(ImpactRange const&) const = default;
};
struct Impact {
	Fields reads = 0, writes = 0;
	std::optional<int> relative_ms;
	std::vector<ImpactRange> ranges;
	// Only a complete, time-independent query can prove absence.
	ValueState state = ValueState::Known;
	bool time_dependent = false;
	bool operator==(Impact const&) const = default;
	[[nodiscard]] bool NoEffect() const { return ranges.empty() && state == ValueState::Known && !time_dependent; }
	[[nodiscard]] std::vector<TextSpan> Spans() const;
};
struct Distortion {
	std::array<double, 6> corners{1, 0, 1, 1, 0, 1};
	// The top left stays fixed. Both input and output use normalized outline coordinates.
	[[nodiscard]] std::array<double, 2> Map(double u, double v) const;
};
struct Jitter {
	std::array<int, 4> limits{}; // Left, right, up, down in eighths of an output pixel.
	int period = 1; // 100 ns ticks
	int seed = 0;
	[[nodiscard]] std::array<double, 2> Offset(int video_ms) const;
};
struct Gradient {
	std::array<unsigned, 4> corners{}; // ASS BGR or transparency, in argument order.
	[[nodiscard]] unsigned At(double x, double y) const;
};
struct Texture {
	TextSpan filename;
	int x = 0, y = 0;
};
struct Explanation {
	TextSpan text;
	PropertyValue value;
	std::string_view unit;
	std::vector<size_t> inputs;
	std::optional<Anchor> position;
	std::optional<double> start_cs, end_cs;
	std::optional<Distortion> distortion;
	std::optional<Gradient> gradient;
	// Decoded text before shaping, only for wrap queries on text runs.
	std::optional<std::string> decoded_text;
	std::optional<Texture> texture;
	std::optional<Jitter> jitter;
	std::optional<std::array<double, 2>> jitter_offset;
};
struct MotionSample {
	std::optional<Anchor> point;
	ValueState state = ValueState::Known;
	std::string_view reason = "line_slot";
};
enum class PositionLevel : std::uint8_t { None, Soft, Hard };
struct LayoutFacts {
	// Source byte of the first command establishing the highest level. A Scroll has no tag byte.
	std::optional<PositionLevel> level;
	std::optional<size_t> byte;
	bool late_fade = false;
};
// ValuesOnly keeps diagnostics and effective values. Explain, Sample and
// Affected require Full because they expose transitive source dependencies.
// DiagnosticsOnly visits every run but only retains the diagnostic inputs.
enum class EvaluateMode : std::uint8_t { Full, ValuesOnly, DiagnosticsOnly };
struct Evaluation {
	EvaluateMode mode = EvaluateMode::Full;
	Snapshot tree;
	Target target;
	EventEffect effect;
	std::vector<Operation> operations;
	std::vector<Write> writes;
	// A single source can set multiple channels. Adjacent runs share the same samples.
	std::map<std::pair<size_t, Fields>, std::variant<Distortion, Jitter, Gradient, Texture>> samples;
	std::vector<Run> runs;
	Property alignment;
	std::optional<Anchor> position;
	std::optional<size_t> origin, fade, vector_clip;
	Property rectangle_clip;
	std::optional<size_t> vector_motion;
	MotionSample vector_offset, moving_origin;
	std::array<double, 4> clip_coordinates{}; // Script space, before provider rounding.
	std::optional<std::array<double, 4>> clip_grid;
	bool timed_clip = false;
	std::optional<int> relative_ms, duration_ms, video_ms;
	std::optional<size_t> placement;
	Fields uncertain_line = 0;
	std::vector<std::pair<Fields, Property>> line_gaps;
	std::optional<size_t> damage;
	// The winning Mod command can have a known XYZ even when its projected anchor is unavailable.
	[[nodiscard]] std::optional<std::array<double, 3>> AuthoredPosition3D() const;
	[[nodiscard]] std::optional<Anchor> OriginPoint() const;
	// Separate slots describe authored geometry, without resolving a pixel mask.
	[[nodiscard]] std::optional<ClipRectangle> RectangleClip() const;
	// Integer rectangle at 1:1 scale, with the provider's input and animation conversions.
	[[nodiscard]] std::optional<ClipRectangle> RectangleClipGrid() const;
	[[nodiscard]] std::optional<ClipPath> VectorClip() const;
	// Classification only. No prediction of collisions, wrapping or rendered bounds.
	[[nodiscard]] LayoutFacts Layout() const;
	[[nodiscard]] bool FullyTransparent() const;
	[[nodiscard]] Impact Affected(size_t node) const;
	[[nodiscard]] std::optional<Explanation> Explain(size_t byte, Fields field) const;
	// Sample fade, composed alpha and syllable progress without changing authored facts.
	[[nodiscard]] std::optional<Explanation> Sample(size_t byte, Fields field) const;
	std::vector<Issue> issues;
};
// Bind once for repeated samples of the same source and renderer. Each
// evaluation owns the operations it annotates while computing run values.
class BoundDialogue {
	Snapshot source, view;
	Target target;
	std::vector<Operation> operations;
	friend Evaluation Evaluate(Snapshot const&, Context const&, EvaluateMode, BoundDialogue const*);

public:
	BoundDialogue(Snapshot const& tree, Target target);
};
Evaluation Evaluate(Snapshot const& tree, Context const& context, EvaluateMode mode = EvaluateMode::Full,
	BoundDialogue const* bound = nullptr);
// Excludes drawings. Unknown if unresolved text could change the answer.
[[nodiscard]] std::optional<bool> HasVerticalText(Snapshot const& tree, Context const& context);

// Geometry expressed in script units, before any layout or frame projection.
[[nodiscard]] constexpr bool IsGeometryScalar(Fields writes) {
	return IsPoseAxis(writes) || writes == field::Spacing ||
		(writes != 0 && ((writes & field::Border) == writes || (writes & field::Shadow) == writes));
}
[[nodiscard]] double SampleNumericChannel(Fields key, double current, double target, double progress);
// The event duration supplies a missing or explicitly zero transform end.
template<class T>
[[nodiscard]] constexpr std::optional<T> TransformEnd(T end, std::optional<std::type_identity_t<T>> duration) {
	return end == 0 ? duration : std::optional<T>{end};
}
[[nodiscard]] std::optional<double> TransformProgress(double elapsed, double start, double end, double acceleration);

enum class FadeStatus : std::uint8_t { Resolved, InvalidArguments, AlphaOutOfRange, MissingDuration };
struct FadeEnvelope {
	std::array<std::int64_t, 7> values{};
	FadeStatus status = FadeStatus::InvalidArguments;
};
[[nodiscard]] Property SampleFade(FadeEnvelope const& fade, std::optional<int> time);
[[nodiscard]] FadeEnvelope ResolveFade(std::span<std::string_view const> arguments, std::optional<int> duration);

// Standard placement arguments borrow the command. An empty result forbids rewriting.
[[nodiscard]] std::vector<std::string_view> ExactPlacementArguments(std::string_view command);
// A fractional edge can land on different target grids. Check the spelling before rounding.
[[nodiscard]] std::optional<double> ParseIntegralClipEdge(std::string_view text);

// Top-level editor projection. The selected slots borrow the bound operations.
struct ClipSelection {
	Operation const *rectangle = nullptr;
	Operation const *path = nullptr;
	bool exact = true;
	int path_scale = 1;
	std::optional<std::array<int, 4>> rectangle_edges;
};
[[nodiscard]] ClipSelection SelectClips(SyntaxTree const& tree, std::span<Operation const> operations);

// Static handles use the leading run before animated modifiers, in standard script units.
struct StaticPose {
	double angle_x = 0, angle_y = 0, angle_z = 0;
	double scale_x = 100, scale_y = 100;
	double shear_x = 0, shear_y = 0;
};
[[nodiscard]] StaticPose LeadingPose(SyntaxTree const& tree, std::vector<Operation> operations, StaticPose style);
}
