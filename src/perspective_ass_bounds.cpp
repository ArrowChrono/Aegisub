// Copyright (c) 2013, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

// Text extent aggregation is adapted from arch1t3cht/Aegisub commit
// 68377edcf8b821acdf063c0eec113f23013654a5. Drawing bounds and the
// effective-state integration are repository-local.

#include "perspective_ass_bounds.h"

#include "ass/syntax_tree.h"
#include "ass_dialogue.h"
#include "ass_style.h"
#include "perspective_ass_state.h"

#include <libaegisub/ass/drawing.h>
#include <libaegisub/ass/text.h>
#include <libaegisub/character_count.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace perspective {
namespace {

using agi::ass::drawing::AssDrawingCompatMode;
using agi::ass::drawing::LexemeType;
using agi::ass::drawing::PathVerb;

struct DrawingSyntax {
	bool invalid = false;
	bool unsupported_spline = false;
};

DrawingSyntax InspectDrawingSyntax(std::string const& drawing) {
	DrawingSyntax result;
	auto const lexemes = agi::ass::drawing::LexDrawing(drawing);
	std::size_t offset = 0;
	for (auto const& lexeme : lexemes) {
		if (lexeme.type == LexemeType::Error)
			result.invalid = true;
		else if (lexeme.type == LexemeType::Command && lexeme.length == 1
			&& (drawing[offset] == 's' || drawing[offset] == 'p' || drawing[offset] == 'c'))
			result.unsupported_spline = true;
		offset += lexeme.length;
	}
	return result;
}

bool IsOnlyDrawingWhitespace(std::string const& drawing) {
	return std::all_of(drawing.begin(), drawing.end(), [](unsigned char value) {
		return value == ' ' || value == '\t' || value == '\r' || value == '\n';
	});
}

std::vector<Vec2> NormalizedDrawingSamples(
	agi::ass::drawing::PathData const& path,
	double divisor) {
	std::vector<Vec2> samples;
	samples.reserve(path.commands.size() * 3);
	auto append = [&](agi::ass::drawing::Point point) {
		samples.push_back({point.x / divisor, point.y / divisor});
	};
	for (auto const& command : path.commands) {
		switch (command.verb) {
			case PathVerb::MoveTo:
			case PathVerb::LineTo:
				append(command.p1);
				break;
			case PathVerb::QuadTo:
			case PathVerb::ConicTo:
				append(command.p1);
				append(command.p2);
				break;
			case PathVerb::CubicTo:
				append(command.p1);
				append(command.p2);
				append(command.p3);
				break;
			case PathVerb::Close:
				break;
		}
	}
	return samples;
}

AssBoundsResult Unsupported(AssBoundsError error, BoundsKind kind) {
	AssBoundsResult result;
	result.error = error;
	result.value.kind = kind;
	return result;
}

AssBoundsResult UnsupportedFont(std::string font) {
	AssBoundsResult result;
	result.error = AssBoundsError::FontUnavailable;
	result.value.kind = BoundsKind::FontUnavailable;
	result.font_name = std::move(font);
	return result;
}

// Decode escapes within each source block, then measure contiguous text together.
void AppendTextLines(std::vector<std::string>& lines, std::string_view text, int wrap_style) {
	if (lines.empty()) {
		lines.emplace_back();
	}
	for (std::size_t index = 0; index < text.size(); ++index) {
		if (text[index] != '\\' || index + 1 >= text.size()) {
			lines.back().push_back(text[index]);
			continue;
		}

		auto const escaped = agi::ass::ClassifyTextEscape(text[index + 1]);
		if (agi::ass::IsLineBreak(escaped, wrap_style)) {
			lines.emplace_back();
			++index;
		}
		else if (escaped != agi::ass::TextEscape::Unrecognized) {
			lines.back().push_back(' ');
			++index;
		}
		else {
			lines.back().push_back(text[index]);
		}
	}
}

AssStyle MakeTextMeasurementStyle(EffectiveAssState::TextStyle const& effective) {
	AssStyle style;
	style.font = effective.font_name;
	style.fontsize = effective.font_size;
	style.spacing = effective.spacing;
	style.bold = effective.font_weight >= 600;
	style.italic = effective.italic;
	style.underline = effective.underline;
	style.strikeout = effective.strikeout;
	style.encoding = effective.encoding;
	// Perspective applies ASS scale after measuring the untransformed text box.
	style.scalex = 100.0;
	style.scaley = 100.0;
	return style;
}

bool ValidMetric(double value) {
	return std::isfinite(value) && value >= 0.0 && value <= MaxAbsCoordinate;
}

bool RequiresAutomaticWrap(double width, EffectiveAssState const& state) {
	auto const& style = state.text_style;
	if (width <= 0.0 || style.wrap_style == 2) return false;
	double const rendered = width * std::abs(state.transform.scale_x) / 100.0;
	return !std::isfinite(style.available_wrap_width) || style.available_wrap_width <= 0.0
		|| !std::isfinite(rendered) || rendered >= style.available_wrap_width;
}

AssBoundsResult EvaluateTextBounds(
	std::vector<std::string> const& lines,
	EffectiveAssState const& state,
	AssTextExtentsProvider provider,
	double layout_aspect, bool check_wrap) {
	auto const& text_style = state.text_style;
	auto style = MakeTextMeasurementStyle(text_style);
	style.spacing *= layout_aspect;
	if (!std::isfinite(style.fontsize) || style.fontsize <= 0.0
		|| style.fontsize > MaxAbsCoordinate
		|| !std::isfinite(style.spacing)
		|| std::abs(style.spacing) > MaxAbsCoordinate)
		return UnsupportedFont(style.font);

	double width = 0.0;
	double height = 0.0;
	for (auto const& line : lines) {
		// CalculateTextExtents historically assumes a non-empty string. Measure
		// one space for line height, but keep a genuinely empty line at zero width.
		std::string const measured_text = line.empty() ? " " : line;
		double line_width = 0.0;
		double line_height = 0.0;
		double descent = 0.0;
		double external_leading = 0.0;
		if (provider && !provider(&style, measured_text, line_width, line_height,
								  descent, external_leading))
			return UnsupportedFont(style.font);
		if (!provider) {
			auto const characters = static_cast<double>(agi::CharacterCount(line, 0));
			line_width = characters * (style.fontsize + style.spacing);
			line_height = style.fontsize;
			descent = 0.0;
			external_leading = 0.0;
		}
		if (line.empty())
			line_width = 0.0;
		line_width /= layout_aspect;
		if (!ValidMetric(line_width) || !ValidMetric(line_height)
			|| !ValidMetric(descent) || !ValidMetric(external_leading))
			return UnsupportedFont(style.font);
		if (check_wrap && RequiresAutomaticWrap(line_width, state))
			return {.error = AssBoundsError::UnsupportedAutomaticWrap};
		width = std::max(width, line_width);
		height += line_height;
		if (!ValidMetric(height))
			return UnsupportedFont(style.font);
	}

	if (width <= 0.0 || height <= 0.0)
		return {AssBoundsError::EmptyGeometry};
	Rect const bounds {0.0, 0.0, width, height};
	auto const geometry_error = ValidateRect(bounds);
	if (geometry_error != GeometryError::None)
		return {AssBoundsError::FontUnavailable, geometry_error};

	AssBoundsResult result;
	result.value.rectangle = bounds;
	result.value.kind = BoundsKind::Text;
	// Explicit line breaks make the line multi-line, and only automatic
	// wrapping could have produced more lines than these (it is rejected
	// above), so the line count here is the rendered line count.
	result.value.multiline_text = lines.size() > 1;
	return result;
}

}

AssBoundsError CheckAssPoseBounds(BaseBounds const& bounds,
	EffectiveAssState const& source, EffectiveAssState const& candidate) {
	if (source.drawing_mode != candidate.drawing_mode || source.drawing_scale != candidate.drawing_scale
		|| source.drawing_baseline_offset != candidate.drawing_baseline_offset)
		return AssBoundsError::DrawingStateMismatch;
	if (source.drawing_mode) return AssBoundsError::None;
	if (source.text_style != candidate.text_style
		|| (bounds.multiline_text && !SamePerspectiveShear(source.transform, candidate.transform)))
		return AssBoundsError::InvalidInput;
	// Text bounds span the widest explicit line before pose scaling.
	return RequiresAutomaticWrap(bounds.rectangle.right - bounds.rectangle.left, candidate)
		? AssBoundsError::UnsupportedAutomaticWrap : AssBoundsError::None;
}

char const* DescribeAssBoundsError(AssBoundsError error) {
	switch (error) {
		case AssBoundsError::None: return "Perspective ASS base bounds evaluated successfully";
		case AssBoundsError::InvalidInput: return "Perspective ASS bounds input is incomplete";
		case AssBoundsError::EmptyGeometry: return "the dialogue has no visible geometry";
		case AssBoundsError::FontUnavailable: return "renderer-compatible text font bounds are unavailable";
		case AssBoundsError::UnsupportedAutomaticWrap: return "automatic text wrapping does not have stable Perspective base bounds; use explicit line breaks or \\q2";
		case AssBoundsError::MixedGeometryRuns: return "mixed text and drawing runs do not have stable base bounds";
		case AssBoundsError::UnsupportedDrawingLayout: return "multiple ASS drawing runs require unsupported glyph layout";
		case AssBoundsError::UnsupportedDrawingCommand: return "ASS B-spline drawing metrics are not supported";
		case AssBoundsError::DrawingStateMismatch: return "the parsed drawing runs do not match the evaluated ASS state";
		case AssBoundsError::InvalidDrawingSyntax: return "the ASS drawing contains invalid syntax";
		case AssBoundsError::InvalidDrawingGeometry: return "the ASS drawing does not produce measurable geometry";
		case AssBoundsError::InvalidDrawingBounds: return "the ASS drawing bounds are degenerate or outside the supported range";
	}
	return "unknown Perspective ASS bounds error";
}

namespace {
AssBoundsResult MeasureBounds(AssBoundsInput const& input, bool check_wrap) {
	if (!input.line || !input.state || !std::isfinite(input.layout_aspect) || input.layout_aspect <= 0.0)
		return {AssBoundsError::InvalidInput};

	auto const& state = *input.state;
	std::string_view remaining = input.line->Text.get();
	int drawing_level = 0;
	std::string drawing;
	std::vector<std::string> lines;
	std::size_t visible_runs = 0;
	std::size_t drawing_runs = 0;
	bool has_drawing = false;
	bool drawing_state_mismatch = false;

	while (!remaining.empty()) {
		auto [kind, text] = aegisub::ass::TakeSourceBlock(remaining, &drawing_level);
		if (kind != aegisub::ass::BlockKind::Text && kind != aegisub::ass::BlockKind::Drawing) {
			continue;
		}
		++visible_runs;

		if (kind == aegisub::ass::BlockKind::Text) {
			AppendTextLines(lines, text, state.text_style.wrap_style);
			continue;
		}

		has_drawing = true;
		++drawing_runs;
		if (drawing_level != state.drawing_scale) {
			drawing_state_mismatch = true;
		}
		if (drawing_runs == 1)
			drawing = text;
	}

	if (!visible_runs)
		return {AssBoundsError::EmptyGeometry};
	if (!lines.empty() && has_drawing) {
		return Unsupported(AssBoundsError::MixedGeometryRuns, BoundsKind::MixedRuns);
	}
	if (!lines.empty()) {
		if (state.drawing_mode || visible_runs != state.geometry_run_count)
			return {AssBoundsError::DrawingStateMismatch};
		return EvaluateTextBounds(lines, state, input.text_extents, input.layout_aspect, check_wrap);
	}
	if (!has_drawing)
		return {AssBoundsError::EmptyGeometry};
	if (drawing_runs > 1)
		return {AssBoundsError::UnsupportedDrawingLayout};
	if (!state.drawing_mode || state.drawing_scale < 1 || state.drawing_scale > 16
		|| drawing_state_mismatch || visible_runs != state.geometry_run_count)
		return {AssBoundsError::DrawingStateMismatch};
	if (IsOnlyDrawingWhitespace(drawing))
		return {AssBoundsError::EmptyGeometry};
	auto const syntax = InspectDrawingSyntax(drawing);
	if (syntax.invalid)
		return {AssBoundsError::InvalidDrawingSyntax};
	if (syntax.unsupported_spline)
		return {AssBoundsError::UnsupportedDrawingCommand};

	auto const path = agi::ass::drawing::ParseAss(
		drawing, AssDrawingCompatMode::VsFilter);
	agi::ass::drawing::Rect raw_bounds;
	if (!agi::ass::drawing::TryGetBounds(path, raw_bounds))
		return {AssBoundsError::InvalidDrawingGeometry};
	agi::ass::drawing::Rect metric_bounds;
	if (!agi::ass::drawing::TryGetControlPointBounds(path, metric_bounds))
		return {AssBoundsError::InvalidDrawingGeometry};

	double const divisor = std::ldexp(1.0, state.drawing_scale - 1);
	double const raw_ascent = std::max(
		metric_bounds.height - state.drawing_baseline_offset, 0.0);
	double const raw_descent = std::max(state.drawing_baseline_offset, 0.0);
	// The renderer positions the outline using clamped ascent/descent. This
	// residual is applied after shear so drawing baseline layout cannot alter
	// the outline's fax/fay geometry.
	double const top_offset = (
		state.drawing_baseline_offset - metric_bounds.height + raw_ascent) / divisor;
	Rect const bounds {
		raw_bounds.x / divisor,
		raw_bounds.y / divisor,
		(raw_bounds.x + raw_bounds.width) / divisor,
		(raw_bounds.y + raw_bounds.height) / divisor,
	};
	auto const geometry_error = ValidateRect(bounds);
	if (geometry_error != GeometryError::None)
		return {AssBoundsError::InvalidDrawingBounds, geometry_error};
	Resolution const alignment_extent {
		metric_bounds.width / divisor,
		(raw_ascent + raw_descent) / divisor,
	};
	if (!std::isfinite(alignment_extent.width)
		|| !std::isfinite(alignment_extent.height)
		|| alignment_extent.width <= 0.0 || alignment_extent.height <= 0.0
		|| alignment_extent.width > MaxAbsCoordinate
		|| alignment_extent.height > MaxAbsCoordinate)
		return {AssBoundsError::InvalidDrawingBounds, GeometryError::InvalidDomain};

	AssBoundsResult result;
	result.value = {
		bounds,
		BoundsKind::Drawing,
		alignment_extent,
		{0.0, top_offset},
		NormalizedDrawingSamples(path, divisor),
	};
	return result;
}
}

AssBoundsResult MeasureUnscaledAssBounds(AssBoundsInput const& input) {
	return MeasureBounds(input, false);
}

AssBoundsResult EvaluateAssBaseBounds(AssBoundsInput const& input) {
	return MeasureBounds(input, true);
}

}
