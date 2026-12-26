#pragma once

#include "override_parameter.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace aegisub::ass {
// Convert SSA override alignment to effective keypad placement.
// Values 1..11 are accepted, and illegal \a4 / \a8 are treated like \a5
// (top-left, \an7). Out-of-range values keep `fallback` (typically the
// event style alignment, or 0 meaning "no override").
inline int NormalizeLegacyAssAlignment(int ssa, int fallback) noexcept {
	switch (ssa) {
		case 1: return 1;
		case 2: return 2;
		case 3: return 3;
		case 4: return 7;
		case 5: return 7;
		case 6: return 8;
		case 7: return 9;
		case 8: return 7;
		case 9: return 4;
		case 10: return 5;
		case 11: return 6;
		default: return fallback;
	}
}

struct TextSpan {
	std::size_t start = 0, length = 0;
	[[nodiscard]] std::size_t End() const { return start + length; }
	bool operator==(TextSpan const&) const = default;
};

enum class Shape : std::uint8_t {
	Decimal,
	Alpha,
	Scalar,
	String,
	Function,
	Transform
};
enum class ScalarType : std::uint8_t { None, Nonnegative, Signed, Alpha, Alignment };
enum class Scope : std::uint8_t {
	Run,
	Line,
	Cursor
};
enum class EmptyMeaning : std::uint8_t {
	Unspecified,
	Reset,
	Required
};
using Fields = std::uint64_t;
namespace field {
constexpr Fields BorderX = 1, BorderY = 2, Border = BorderX | BorderY, Size = 4, Blur = 8,
				 Alpha1 = 16, Alpha2 = 32, Alpha3 = 64, Alpha4 = 128, Alpha = 240,
				 ScaleX = 256, ScaleY = 512, Scale = ScaleX | ScaleY, Font = 1 << 10, Encoding = 1 << 11, Weight = 1 << 12, Italic = 1 << 13, Underline = 1 << 14, Strike = 1 << 15,
				 Spacing = 1 << 16, RotateX = 1 << 17, RotateY = 1 << 18, RotateZ = 1 << 19, ShearX = 1 << 20, ShearY = 1 << 21, Edge = 1 << 22,
				 ShadowX = 1 << 23, ShadowY = 1 << 24, Shadow = ShadowX | ShadowY, Color1 = 1 << 25, Color2 = 1 << 26, Color3 = 1 << 27, Color4 = 1 << 28, Colors = Color1 | Color2 | Color3 | Color4,
				 Style = (1ULL << 29) - 1, Position = 1ULL << 29, Alignment = 1ULL << 30, Origin = 1ULL << 31, Clip = 1ULL << 32, Fade = 1ULL << 33,
				 Drawing = 1ULL << 34, Baseline = 1ULL << 35, Karaoke = 1ULL << 36, Wrap = 1ULL << 37,
				 ShiftX = 1ULL << 38, ShiftY = 1ULL << 39, Orientation = 1ULL << 40, Depth = 1ULL << 41, Orthogonal = 1ULL << 42,
				 BlurX = 1ULL << 43, BlurY = 1ULL << 44, BlurAxes = BlurX | BlurY,
				 RandomX = 1ULL << 45, RandomY = 1ULL << 46, RandomZ = 1ULL << 47, RandomSeed = 1ULL << 48,
				 RandomAxes = RandomX | RandomY | RandomZ,
				 Blend = 1ULL << 49, Distort = 1ULL << 50, Jitter = 1ULL << 51,
				 GradientColor1 = 1ULL << 52, GradientAlpha1 = 1ULL << 56,
				 GradientColors = 15 * GradientColor1, GradientAlphas = 15 * GradientAlpha1, Gradients = GradientColors | GradientAlphas,
				 Image1 = 1ULL << 60, Images = 15 * Image1,
				 ModStyle = ShiftX | ShiftY | Orientation | Depth | Orthogonal | BlurAxes | RandomAxes | RandomSeed | Blend | Distort | Jitter | Gradients | Images, All = ~Fields{0};
}
constexpr Fields NumericFontFields = field::Size | field::Encoding | field::Weight | field::Italic | field::Underline | field::Strike;
[[nodiscard]] constexpr bool IsNumericFontField(Fields writes) {
	return writes != 0 && (writes & NumericFontFields) == writes;
}
// Domain for writing a static value. Animated channels clamp at different stages.
// The combined shadow distance is nonnegative. Each axis is signed.
[[nodiscard]] constexpr bool IsNonnegativeMetric(Fields writes) {
	constexpr Fields metrics = field::Border | field::Scale | field::Blur | field::Edge;
	return writes == field::Shadow || (writes != 0 && (writes & metrics) == writes);
}
constexpr Fields PoseAxes = field::RotateX | field::RotateY | field::RotateZ | field::Scale | field::ShearX | field::ShearY;
[[nodiscard]] constexpr bool IsPoseAxis(Fields writes) {
	return writes != 0 && (writes & PoseAxes) == writes;
}
// Behavior inside a transform. Argument-specific resets can override interpolation.
enum class TransformMode : std::uint8_t { Unsupported, Interpolate, Immediate, Weight, Nested };
struct TagDefinition {
	std::string_view name;
	Shape shape;
	Scope scope;
	Fields writes;
	std::string_view parameters, unit;
	EmptyMeaning empty;
	TransformMode transform;
	bool automatic_fix = false;
	ScalarType scalar = ScalarType::None;
	// Required arguments before the optional pair of motion timestamps.
	std::uint8_t motion_arguments = 0;
	// Missing for dialect-only commands. An empty signature is a parameterless reset.
	std::optional<std::span<EditorParameter const>> editor;
	[[nodiscard]] std::span<EditorParameter const> EditorParameters(size_t slots) const;
	[[nodiscard]] bool AcceptsLetterSuffix() const { return shape == Shape::String || shape == Shape::Decimal || shape == Shape::Alpha; }
	[[nodiscard]] bool Constructible() const;
	[[nodiscard]] bool ReplaceableCompound() const;
	// Only the source scalar API uses this grant. Final-property edits have a separate grammar.
	[[nodiscard]] bool Writable() const { return scalar != ScalarType::None; }
};
// Count the modifier list as the last slot. Callers supply either the
// authored editor slots or the nonempty slots of the target projection.
struct TransformArguments {
	static constexpr std::uint8_t time_mask = 0b1100;
	static constexpr std::uint8_t acceleration_mask = 0b1010;
	static constexpr std::size_t max_slots = 4;
	std::size_t count;
	[[nodiscard]] constexpr bool Valid() const { return count >= 1 && count <= max_slots; }
	[[nodiscard]] constexpr bool HasTimes() const { return Valid() && (time_mask & (1U << (count - 1))) != 0; }
	[[nodiscard]] constexpr bool HasAcceleration() const { return Valid() && (acceleration_mask & (1U << (count - 1))) != 0; }
};
// The long fade form uses durations only when both outer slots are sentinels.
[[nodiscard]] constexpr bool UsesFadeDurations(std::int64_t first, std::int64_t last) {
	return first == -1 && last == -1;
}
struct Recognition {
	std::string_view name;
	bool ambiguous = false;
};
struct Issue {
	std::string_view code;
	TextSpan span;
	std::optional<TextSpan> related;
	[[nodiscard]] std::string_view Category() const;
	[[nodiscard]] std::string_view Severity() const;
	bool operator==(Issue const&) const = default;
};
enum class ValueStatus : std::uint8_t {
	Valid,
	Empty,
	Invalid,
	Opaque
};
struct Value {
	ValueStatus status = ValueStatus::Opaque;
	std::optional<double> number;
	TextSpan digits;
	std::optional<Issue> issue;
	bool operator==(Value const&) const = default;
};
std::span<TagDefinition const> Definitions();
TagDefinition const *Lookup(std::string_view name);
// The first definition for a single channel supplies its query spelling and unit.
[[nodiscard]] TagDefinition const *FindFieldDefinition(Fields field);
[[nodiscard]] TagDefinition const& FieldDefinition(Fields field);
// The name borrows the input immediately following the backslash.
Recognition Recognize(std::string_view command);
// Numeric fsc is ambiguous until a renderer target has been selected.
[[nodiscard]] constexpr bool HasNumericScaleSuffix(std::string_view name) {
	return name.starts_with("fsc") && name.size() > 3 && name[3] >= '0' && name[3] <= '9';
}
// Longest legacy prefix after the backslash, even before a letter.
[[nodiscard]] TagDefinition const *RecognizeEditorPrefix(std::string_view command);
// Both require the complete token. Tag numbers allow exponents, fixed decimals do not.
[[nodiscard]] std::optional<double> ParseTagDecimal(std::string_view text);
[[nodiscard]] std::optional<double> ParseTagNumber(std::string_view text);
// Complete signed decimal token, without prefix recovery or integer wrapping.
[[nodiscard]] std::optional<int> ParseTagInteger(std::string_view raw);
// Base ten target read. Skip horizontal padding and stop at the first non-digit.
[[nodiscard]] std::optional<int> ParseTagIntegerPrefix(std::string_view raw);
// Explicit vector clip levels accepted by geometry operations.
[[nodiscard]] std::optional<int> ParseVectorClipScale(std::string_view raw);
// Spans are relative to the untrimmed argument. Only writable scalars are typed.
Value ParseValue(std::string_view name, std::string_view raw);
// The first alignment command occupies the slot even on style fallback (zero).
struct AlignmentValue {
	int keypad;
	bool invalid;
};
struct AlignmentCommand {
	std::string_view name;
	std::string_view argument;
	[[nodiscard]] AlignmentValue Resolve() const;
};
[[nodiscard]] std::optional<AlignmentCommand> ReadAlignment(std::string_view command);
// A standard override command without its backslash. An empty view resets to the event style.
[[nodiscard]] std::optional<std::string_view> ResetArgument(std::string_view command);
// A balanced editor list can span more bytes than the renderer consumes.
[[nodiscard]] constexpr bool HasNestedFontArgument(std::string_view raw) {
	auto const open = raw.find('(');
	return open != std::string_view::npos && raw.find('(', open + 1) < raw.find(')', open + 1);
}
// Numeric font arguments use the first nonempty slot before the first closing delimiter.
[[nodiscard]] std::string_view FontNumberArgument(std::string_view raw);
// The returned family borrows the argument. Empty means restore the target's baseline.
[[nodiscard]] std::string_view FontFamilyArgument(std::string_view raw);
[[nodiscard]] bool IsFontReset(std::string_view argument);
// Final-value edits accept only absolute spellings. This does not grant Lua writes.
struct AbsoluteValue {
	std::string argument;
	std::optional<double> number;
};
AbsoluteValue ParseAbsolute(std::string_view name, std::string_view argument);
std::string FormatAbsolute(std::string_view name, double number);
std::optional<double> ColorValue(std::string_view raw);
// Ordinary overrides use a case-sensitive prefix even when the lexical value is valid.
[[nodiscard]] std::optional<double> ReadOverrideChannel(std::string_view raw, bool color);
std::optional<std::string> FormatValue(std::string_view name, double number);
}
