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
//
// Aegisub Project http://www.aegisub.org/

#include "resolution_resampler.h"

#include "ass_compat.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "numeric_utils.h"
#include "translation_service.h"

#include <libaegisub/exception.h>
#include <libaegisub/split.h>
#include <libaegisub/string_utils.h>
#include <libaegisub/util.h>
#include <libaegisub/ycbcr_conv.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <string_view>

using enum ResampleSettings::Edge;

bool ResampleAspectRatioChanged(int source_x, int source_y, int dest_x, int dest_y) {
	if (source_x <= 0 || source_y <= 0 || dest_x <= 0 || dest_y <= 0) return false;
	// Compare against 1% of the destination ratio without rounding at the boundary.
	auto source = int64_t{source_x} * dest_y;
	auto dest = int64_t{dest_x} * source_y;
	return std::abs(source - dest) > dest / 100;
}

static const std::string names[] = {
	"None",
	"TV.601", "PC.601",
	"TV.709", "PC.709",
	"TV.FCC", "PC.FCC",
	"TV.240M", "PC.240M"
};

YCbCrMatrix MatrixFromString(std::string const& str) {
	if (str.empty()) return YCbCrMatrix::tv_709;
	auto pos = std::find(std::begin(names), std::end(names), str);
	if (pos == std::end(names))
		return YCbCrMatrix::rgb;
	return static_cast<YCbCrMatrix>(std::distance(std::begin(names), pos));
}

std::string MatrixToString(YCbCrMatrix mat) {
	return names[static_cast<int>(mat)];
}

std::vector<std::string> MatrixNames() {
	return {std::begin(names), std::end(names)};
}

namespace {
	void check_dimensions(int64_t width, int64_t height) {
		if (width <= 0 || height <= 0 || width > INT_MAX || height > INT_MAX)
			throw agi::InvalidInputException(_("The resolution including margins must be positive and within the supported range."));
	}

	double checked(double value) {
		if (!std::isfinite(value))
			throw agi::InvalidInputException(_("A resampled value is outside the supported range."));
		return value;
	}

	int checked_int(auto value) {
		if (!(value >= INT_MIN && value <= INT_MAX))
			throw agi::InvalidInputException(_("A resampled value is outside the supported range."));
		return static_cast<int>(value);
	}

	std::string transform_drawing(std::string const& drawing, int shift_x, int shift_y, double scale_x, double scale_y) {
		if (shift_x == 0 && shift_y == 0 && scale_x == 1 && scale_y == 1) return drawing;
		bool is_x = true;
		std::string final;
		final.reserve(drawing.size());

		for (auto const& cur : agi::Split(drawing, ' ')) {
			double val;
			if (agi::util::try_parse(agi::str(cur), &val)) {
				if (is_x)
					val = (val + shift_x) * scale_x;
				else
					val = (val + shift_y) * scale_y;
				final += float_to_string(checked(val));
				final += ' ';
				is_x = !is_x;
			}
			else if (cur.size() == 1) {
				char c = tolower(cur[0]);
				if (c == 'm' || c == 'n' || c == 'l' || c == 'b' || c == 's' || c == 'p' || c == 'c') {
					is_x = true;
					final += c;
					final += ' ';
				}
			}
		}

		if (final.size())
			final.pop_back();
		return final;
	}

	struct resample_state {
		const int *margin;
		double rx;
		double ry;
		double rm;
		double ar;
		agi::ycbcr_converter conv;
		bool convert_colors;
	};

	bool clamp_resampled_override_value(std::string const& name) {
		return name == "\\bord"
			|| name == "\\xbord"
			|| name == "\\ybord"
			|| name == "\\shad"
			|| name == "\\be"
			|| name == "\\blur"
			|| name == "\\fscx"
			|| name == "\\fscy";
	}

	void resample_tag(std::string const& name, AssOverrideParameter *cur, resample_state const& state) {
		double resizer = 1.0;
		int shift = 0;

		switch (cur->classification) {
			case AssParameterClass::ABSOLUTE_SIZE_X:
				resizer = state.rx;
				break;

			case AssParameterClass::ABSOLUTE_SIZE_Y:
				resizer = state.ry;
				break;

			case AssParameterClass::ABSOLUTE_SIZE_XY:
				resizer = state.rm;
				break;

			case AssParameterClass::ABSOLUTE_POS_X:
				resizer = state.rx;
				shift = state.margin[LEFT];
				break;

			case AssParameterClass::ABSOLUTE_POS_Y:
				resizer = state.ry;
				shift = state.margin[TOP];
				break;

			case AssParameterClass::RELATIVE_SIZE_X:
				resizer = state.ar;
				break;

			case AssParameterClass::RELATIVE_SIZE_Y:
				break;

			case AssParameterClass::DRAWING: {
				cur->Set(transform_drawing(
					cur->Get<std::string>(),
					state.margin[LEFT], state.margin[TOP], state.rx, state.ry));
				return;
			}

			case AssParameterClass::COLOR:
				if (state.convert_colors)
					cur->Set<std::string>(AssCompat::FormatOverrideColor(state.conv.rgb_to_rgb(cur->Get<agi::Color>())));
				return;

			default:
				return;
		}

		if (resizer == 1 && shift == 0) return;
		VariableDataType curType = cur->GetType();
		if (curType == VariableDataType::FLOAT) {
			auto original = cur->Get<double>();
			auto value = checked((original + shift) * resizer);
			if (clamp_resampled_override_value(name))
				value = std::max(value, 0.0);
			if (value != original) cur->Set(value);
		}
		else if (curType == VariableDataType::INT) {
			auto original = cur->Get<int>();
			auto value = checked_int(std::round((static_cast<double>(original) + shift) * resizer));
			if (clamp_resampled_override_value(name))
				value = std::max(value, 0);
			if (value != original) cur->Set<int>(value);
		}
	}

	// The parser trims parameters. Splice only the changed values into the original
	// bytes so whitespace, omitted arguments and unrelated tags survive, even in \t.
	std::string resample_block(AssDialogueBlockOverride& block, resample_state const& state) {
		std::string_view body = block.GetRawText();
		std::string result;
		for (auto& tag : block.Tags) {
			auto raw = TakeOverrideTag(body);
			// The general parser counts trailing bytes as an extra parameter.
			// Ignore whitespace for argument binding only, keeping it in the output.
			if (raw.ends_with(' ') || raw.ends_with('\t')) {
				auto trimmed = agi::util::strings::trim_right_copy(raw);
				if (trimmed.ends_with(')')) tag.SetText(trimmed);
			}
			result += tag.Name;
			raw.remove_prefix(tag.Name.size());
			for (auto& param : tag.Params) {
				if (param.omitted || param.empty) continue;
				auto value = param.Get<std::string>();
				auto pos = raw.find(value);
				if (pos == std::string_view::npos)
					throw agi::InternalError("Parsed override does not match its source");
				result.append(raw.substr(0, pos));
				if (param.GetType() == VariableDataType::BLOCK)
					result += resample_block(*param.Get<AssDialogueBlockOverride*>(), state);
				else {
					resample_tag(tag.Name, &param, state);
					result += param.Get<std::string>();
				}
				raw.remove_prefix(pos + value.size());
			}
			result.append(raw);
		}
		return result;
	}

	std::string resample_text(AssDialogue const& line, resample_state const& state) {
		std::string text;
		for (auto const& block : line.ParseTags()) {
			if (block->GetType() == AssBlockType::OVERRIDE)
				text += "{" + resample_block(static_cast<AssDialogueBlockOverride&>(*block), state) + "}";
			else if (block->GetType() == AssBlockType::DRAWING)
				text += transform_drawing(block->GetRawText(), 0, 0, state.rx / state.ar, state.ry);
			else
				text += block->GetRawText();
		}
		return text;
	}

	void resample_margins(std::array<int, 3>& margins, resample_state const& state, bool dialogue) {
		for (size_t i = 0; i < margins.size(); ++i) {
			if (dialogue && margins[i] == 0) continue; // Inherit the style margin.
			auto value = (static_cast<double>(margins[i]) + state.margin[i]) * (i < 2 ? state.rx : state.ry);
			margins[i] = checked_int(std::round(value));
		}
	}

	void resample_style(resample_state const& state, AssStyle& style) {
		if (state.ry != 1)
			style.fontsize = checked_int(std::round(style.fontsize * state.ry));
		style.outline_w = checked(style.outline_w * state.ry);
		style.shadow_w = checked(style.shadow_w * state.ry);
		style.spacing = checked(style.spacing * state.ry);
		style.scalex = checked(style.scalex * state.ar);
		resample_margins(style.Margin, state, false);
		if (state.convert_colors) {
			style.primary = state.conv.rgb_to_rgb(style.primary);
			style.secondary = state.conv.rgb_to_rgb(style.secondary);
			style.outline = state.conv.rgb_to_rgb(style.outline);
			style.shadow = state.conv.rgb_to_rgb(style.shadow);
		}
		style.UpdateData();
	}

	agi::ycbcr_matrix matrix(YCbCrMatrix mat) {
		switch (mat) {
			case YCbCrMatrix::rgb: return agi::ycbcr_matrix::bt601;
			case YCbCrMatrix::tv_601:  case YCbCrMatrix::pc_601:  return agi::ycbcr_matrix::bt601;
			case YCbCrMatrix::tv_709:  case YCbCrMatrix::pc_709:  return agi::ycbcr_matrix::bt709;
			case YCbCrMatrix::tv_fcc:  case YCbCrMatrix::pc_fcc:  return agi::ycbcr_matrix::fcc;
			case YCbCrMatrix::tv_240m: case YCbCrMatrix::pc_240m: return agi::ycbcr_matrix::smpte_240m;
		}
		throw agi::InternalError("Invalid matrix");
	}

	agi::ycbcr_range range(YCbCrMatrix mat) {
		switch (mat) {
			case YCbCrMatrix::rgb:
			case YCbCrMatrix::tv_601:
			case YCbCrMatrix::tv_709:
			case YCbCrMatrix::tv_fcc:
			case YCbCrMatrix::tv_240m:
				return agi::ycbcr_range::tv;
			case YCbCrMatrix::pc_601:
			case YCbCrMatrix::pc_709:
			case YCbCrMatrix::pc_fcc:
			case YCbCrMatrix::pc_240m:
				return agi::ycbcr_range::pc;
		}
		throw agi::InternalError("Invalid matrix");
	}
}

int ApplyScriptResolution(AssFile& file, int width, int height) {
	check_dimensions(width, height);
	auto x = std::to_string(width);
	auto y = std::to_string(height);
	if (file.GetScriptInfo("PlayResX") == x && file.GetScriptInfo("PlayResY") == y
		&& file.GetScriptInfo("LayoutResX") == x && file.GetScriptInfo("LayoutResY") == y)
		return 0;
	file.SetResolution(ScriptResolutionType::None, width, height);
	return AssFile::COMMIT_SCRIPTINFO;
}

int ApplyResample(AssFile& file, ResampleSettings settings) {
	int width = settings.source_x, height = settings.source_y;
	int dest_x = settings.dest_x, dest_y = settings.dest_y;
	check_dimensions(width, height);
	check_dimensions(dest_x, dest_y);
	bool changed = ResampleAspectRatioChanged(width, height, dest_x, dest_y);
	auto mode = settings.ar_mode;
	auto& margin = settings.margin;
	if (!changed || mode != ResampleARMode::Manual)
		std::ranges::fill(margin, 0);
	if (changed && (mode == ResampleARMode::AddBorder || mode == ResampleARMode::RemoveBorder)) {
		// Keep historical truncation toward zero for symmetric automatic borders.
		auto delta = int64_t{height} * dest_x - int64_t{width} * dest_y;
		if ((delta > 0) == (mode == ResampleARMode::AddBorder))
			margin[LEFT] = margin[RIGHT] = checked_int(delta / (2LL * dest_y));
		else
			margin[TOP] = margin[BOTTOM] = checked_int(-delta / (2LL * dest_x));
	}
	auto effective_x = int64_t{width} + margin[LEFT] + margin[RIGHT];
	auto effective_y = int64_t{height} + margin[TOP] + margin[BOTTOM];
	check_dimensions(effective_x, effective_y);
	auto rx = static_cast<double>(dest_x) / effective_x;
	auto ry = static_cast<double>(dest_y) / effective_y;
	bool stretch = (mode == ResampleARMode::Stretch || mode == ResampleARMode::Manual)
		&& ResampleAspectRatioChanged(static_cast<int>(effective_x), static_cast<int>(effective_y), dest_x, dest_y);
	bool colors = settings.source_matrix != settings.dest_matrix
		&& settings.source_matrix != YCbCrMatrix::rgb && settings.dest_matrix != YCbCrMatrix::rgb;
	if (!colors && rx == 1 && ry == 1 && std::ranges::all_of(margin, [](int offset) { return offset == 0; }))
		return ApplyScriptResolution(file, dest_x, dest_y);

	resample_state state{
		.margin = margin, .rx = rx, .ry = ry, .rm = rx == ry ? rx : std::sqrt(rx * ry),
		.ar = stretch ? rx / ry : 1.0,
		.conv = agi::ycbcr_converter{matrix(settings.source_matrix), range(settings.source_matrix),
			matrix(settings.dest_matrix), range(settings.dest_matrix)},
		.convert_colors = colors
	};

	// Finish all fallible numeric conversions before installing any changes. Keep
	// intrusive list nodes in place so selection and active-row borrows stay valid.
	int changes = 0;
	std::vector<std::pair<AssStyle *, AssStyle>> styles;
	for (auto& style : file.Styles) {
		auto updated = style;
		resample_style(state, updated);
		if (updated.GetEntryData() != style.GetEntryData()) {
			styles.emplace_back(&style, std::move(updated));
			changes |= AssFile::COMMIT_STYLES;
		}
	}
	struct EventEdit {
		AssDialogue *line;
		std::array<int, 3> margins;
		decltype(AssDialogue::Text) text;
	};
	std::vector<EventEdit> events;
	for (auto& line : file.Events) {
		if (line.Comment && (line.Effect.get().starts_with("template") || line.Effect.get().starts_with("code")))
			continue;
		auto margins = line.Margin;
		resample_margins(margins, state, true);
		auto text = resample_text(line, state);
		if (margins == line.Margin && text == line.Text.get()) continue;
		if (margins != line.Margin) changes |= AssFile::COMMIT_DIAG_META;
		if (text != line.Text.get()) changes |= AssFile::COMMIT_DIAG_TEXT;
		events.emplace_back(&line, margins, decltype(line.Text){std::move(text)});
	}

	changes |= ApplyScriptResolution(file, dest_x, dest_y);
	if (colors && file.GetScriptInfo("YCbCr Matrix") != MatrixToString(settings.dest_matrix)) {
		file.SetScriptInfo("YCbCr Matrix", MatrixToString(settings.dest_matrix));
		changes |= AssFile::COMMIT_SCRIPTINFO;
	}
	for (auto& [style, updated] : styles)
		*style = std::move(updated);
	for (auto& edit : events) {
		edit.line->Margin = edit.margins;
		edit.line->Text = edit.text;
	}
	return changes;
}

void ResampleResolution(AssFile *file, ResampleSettings settings) {
	if (auto changes = ApplyResample(*file, settings))
		file->Commit(_("resolution resampling"), changes);
}
