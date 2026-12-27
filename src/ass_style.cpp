// Copyright (c) 2005, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

/// @file ass_style.cpp
/// @brief Class for style definitions in subtitles
/// @ingroup subs_storage
///

#include "ass_style.h"

#include "ass_compat.h"
#include "ass_parse_error.h"

#include <libaegisub/split.h>
#include <libaegisub/string_utils.h>
#include <libaegisub/util.h>

#include <algorithm>

AssStyle::AssStyle() {
	UpdateData();
}

AssEntryGroup AssStyle::Group() const { return AssEntryGroup::STYLE; }

namespace {
double non_negative(double value) {
	return std::max(value, 0.0);
}

void append_style_field(std::string& line, std::string const& value, bool& first) {
	if (!first)
		line.push_back(',');
	line.append(value);
	first = false;
}

class parser {
	agi::split_iterator<agi::StringRange::const_iterator> pos;

	std::string next_tok() {
		if (pos.eof())
			throw SubtitleFormatParseError("Malformed style: not enough fields");
		return agi::util::strings::trim_copy(agi::str(*pos++));
	}

public:
	parser(std::string const& str) {
		auto colon = find(str.begin(), str.end(), ':');
		if (colon != str.end())
			pos = agi::Split(agi::StringRange(colon + 1, str.end()), ',');
	}

	void check_done() const {
		if (!pos.eof())
			throw SubtitleFormatParseError("Malformed style: too many fields");
	}

	std::string next_str() { return next_tok(); }
	agi::Color next_color() {
		agi::Color color;
		if (!AssCompat::ParseStyleColor(next_tok(), color))
			throw SubtitleFormatParseError("Malformed style: bad color field");
		return color;
	}

	int next_int() {
		int value = 0;
		if (!AssCompat::ParseInteger(next_tok(), value))
			throw SubtitleFormatParseError("Malformed style: bad int field");
		return value;
	}

	double next_double() {
		double value = 0.0;
		if (!AssCompat::ParseFloat(next_tok(), value))
			throw SubtitleFormatParseError("Malformed style: bad double field");
		return value;
	}

	void skip_token() {
		if (!pos.eof())
			++pos;
	}
};
}

AssStyle::AssStyle(std::string const& str, int version) {
	parser p(str);

	name = p.next_str();
	font = p.next_str();
	fontsize = p.next_double();

	if (version != 0) {
		primary = p.next_color();
		secondary = p.next_color();
		outline = p.next_color();
		shadow = p.next_color();
	}
	else {
		primary = p.next_color();
		secondary = p.next_color();

		// Skip tertiary color
		p.skip_token();

		// Read shadow/outline color
		outline = p.next_color();
		shadow = outline;
	}

	bold = !!p.next_int();
	italic = !!p.next_int();

	if (version != 0) {
		underline = !!p.next_int();
		strikeout = !!p.next_int();

		scalex = p.next_double();
		scaley = p.next_double();
		spacing = p.next_double();
		angle = p.next_double();
	}
	else {
		// SSA defaults
		underline = false;
		strikeout = false;

		scalex = DefaultScale;
		scaley = DefaultScale;
		spacing = DefaultSpacing;
		angle = DefaultAngle;
	}

	borderstyle = p.next_int();
	outline_w = p.next_double();
	shadow_w = p.next_double();
	alignment = p.next_int();

	if (version == 0)
		alignment = SsaToAss(alignment);

	Margin[0] = agi::util::mid(MinMargin, p.next_int(), MaxMargin);
	Margin[1] = agi::util::mid(MinMargin, p.next_int(), MaxMargin);
	Margin[2] = agi::util::mid(MinMargin, p.next_int(), MaxMargin);

	// Skip alpha level
	if (version == 0)
		p.skip_token();

	encoding = p.next_int();

	p.check_done();

	UpdateData();
}

bool AssStyle::HasSameProperties(AssStyle const& other) const {
	return font == other.font
		&& fontsize == other.fontsize
		&& primary == other.primary
		&& secondary == other.secondary
		&& outline == other.outline
		&& shadow == other.shadow
		&& bold == other.bold
		&& italic == other.italic
		&& underline == other.underline
		&& strikeout == other.strikeout
		&& scalex == other.scalex
		&& scaley == other.scaley
		&& spacing == other.spacing
		&& angle == other.angle
		&& borderstyle == other.borderstyle
		&& outline_w == other.outline_w
		&& shadow_w == other.shadow_w
		&& alignment == other.alignment
		&& Margin == other.Margin
		&& encoding == other.encoding;
}

AssStyle AssStyle::RenderedDefinition() const {
	auto copy = *this;
	copy.Serialize(true);
	return copy;
}

void AssStyle::UpdateData() {
	Serialize(false);
}

void AssStyle::Serialize(bool capture_values) {
	AssCompat::NormalizeStyleField(name);
	AssCompat::NormalizeStyleField(font);

	data = "Style: ";
	bool first = true;
	auto append = [&](std::string const& value) { append_style_field(data, value, first); };

	// Capture numeric output without running the editor parser, which trims
	// whitespace from font names that pinterf distinguishes for alias allocation.
	auto decimal = [&](double& value, bool clamp) {
		auto text = AssCompat::FormatFloat(clamp ? non_negative(value) : value);
		if (capture_values && !AssCompat::ParseFloat(text, value))
			throw SubtitleFormatParseError("Invalid serialized style number");
		append(text);
	};

	append(name);
	append(font);
	decimal(fontsize, false);
	append(AssCompat::FormatStyleColor(primary));
	append(AssCompat::FormatStyleColor(secondary));
	append(AssCompat::FormatStyleColor(outline));
	append(AssCompat::FormatStyleColor(shadow));
	append(AssCompat::FormatInteger(bold ? -1 : 0));
	append(AssCompat::FormatInteger(italic ? -1 : 0));
	append(AssCompat::FormatInteger(underline ? -1 : 0));
	append(AssCompat::FormatInteger(strikeout ? -1 : 0));
	decimal(scalex, true);
	decimal(scaley, true);
	decimal(spacing, true);
	decimal(angle, false);
	append(AssCompat::FormatInteger(borderstyle));
	decimal(outline_w, true);
	decimal(shadow_w, true);
	append(AssCompat::FormatInteger(alignment));
	append(AssCompat::FormatInteger(Margin[0]));
	append(AssCompat::FormatInteger(Margin[1]));
	append(AssCompat::FormatInteger(Margin[2]));
	append(AssCompat::FormatInteger(encoding));
}

void AssStyle::SwapFontState(AssStyle& other) noexcept {
	font.swap(other.font);
	std::swap(bold, other.bold);
	std::swap(italic, other.italic);
	data.swap(other.data);
}

void AssStyle::SwapMatchState(AssStyle& other) noexcept {
	std::swap(fontsize, other.fontsize);
	std::swap(scalex, other.scalex);
	std::swap(spacing, other.spacing);
	std::swap(primary, other.primary);
	std::swap(secondary, other.secondary);
	std::swap(outline, other.outline);
	std::swap(shadow, other.shadow);
	std::swap(outline_w, other.outline_w);
	std::swap(shadow_w, other.shadow_w);
	Margin.swap(other.Margin);
	data.swap(other.data);
}

int AssStyle::AssToSsa(int ass_align) {
	switch (ass_align) {
		case 1:  return 1;
		case 2:  return 2;
		case 3:  return 3;
		case 4:  return 9;
		case 5:  return 10;
		case 6:  return 11;
		case 7:  return 5;
		case 8:  return 6;
		case 9:  return 7;
		default: return 2;
	}
}

int AssStyle::SsaToAss(int ssa_align) {
	switch(ssa_align) {
		case 1:  return 1;
		case 2:  return 2;
		case 3:  return 3;
		case 5:  return 7;
		case 6:  return 8;
		case 7:  return 9;
		case 9:  return 4;
		case 10: return 5;
		case 11: return 6;
		default: return 2;
	}
}
