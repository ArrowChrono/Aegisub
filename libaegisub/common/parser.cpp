// Copyright (c) 2012, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "parser.h"
#include "libaegisub/color.h"
#include <libaegisub/util.h>
#include <fast_float/fast_float.h>
#include <charconv>
#include <cstddef>
#include <string_view>

namespace {
using View = std::string_view;
bool Consume(View& input, char c) {
	if (!input.starts_with(c)) return false;
	input.remove_prefix(1);
	return true;
}
void Blanks(View& input) {
	while (!input.empty() && (input.front() == ' ' || input.front() == '\t')) input.remove_prefix(1);
}
bool Integer(View& input, int& value) {
	auto text = input;
	if (Consume(text, '+') && text.starts_with('-')) return false;
	if (text.empty()) return false;
	auto result = std::from_chars(text.data(), text.data() + text.size(), value);
	if (result.ec != std::errc{}) return false;
	input.remove_prefix(result.ptr - input.data());
	return true;
}
bool Hex(View& input, size_t digits, unsigned& value) {
	if (input.size() < digits) return false;
	auto end = input.data() + digits;
	auto result = std::from_chars(input.data(), end, value, 16);
	if (result.ec != std::errc{} || result.ptr != end) return false;
	input.remove_prefix(digits);
	return true;
}
bool Component(View& input, unsigned char& channel) {
	Blanks(input);
	unsigned value = 0;
	size_t i = 0;
	while (i < input.size() && i < 3 && input[i] >= '0' && input[i] <= '9') {
		value = value * 10 + (input[i] - '0');
		if (value > 255) return false;
		channel = static_cast<unsigned char>(value);
		++i;
	}
	input.remove_prefix(i);
	Blanks(input);
	return i > 0;
}
}

bool agi::parser::parse(Color& dst, std::string const& str) {
	View text = str;
	if (text.starts_with("rgb(")) {
		text.remove_prefix(4);
		return Component(text, dst.r) && Consume(text, ',') && Component(text, dst.g) && Consume(text, ',') && Component(text, dst.b) && text == ")";
	}
	if (Consume(text, '#')) {
		for (size_t width : {2u, 1u}) {
			auto next = text;
			auto channel = [&](unsigned char& byte) {
				unsigned n = 0;
				if (!Hex(next, width, n)) return false;
				byte = static_cast<unsigned char>(width == 2 ? n : n * 17);
				return true;
			};
			if (!channel(dst.r) || !channel(dst.g) || !channel(dst.b)) continue;
			if (width == 2) channel(dst.a);
			return next.empty();
		}
		return false;
	}
	// A decimal prefix wins before end-of-input validation. Even a failed
	// trailing check exposes the channels already read by the legacy API.
	int decimal = 0;
	unsigned color = 0;
	if (Integer(text, decimal))
		color = static_cast<unsigned>(decimal);
	else {
		Consume(text, '&');
		if (!Consume(text, 'H')) Consume(text, 'h');
		if (!Hex(text, 8, color) && !Hex(text, 6, color)) return false;
		Consume(text, '&');
	}
	dst = Color(color & 255, (color >> 8) & 255, (color >> 16) & 255, color >> 24);
	Blanks(text);
	return text.empty();
}

namespace agi::util {
std::from_chars_result try_parse(char const *first, char const *last, double& out, std::chars_format format) {
	if (first == last) {
		return {.ptr = first, .ec = std::errc::invalid_argument};
	}
	// Both fast_float and MSVC can write zero or infinity on range errors.
	double value;
	std::from_chars_result result;
	auto const *digits = *first == '-' ? first + 1 : first;
	// Preserve the platform's NaN payloads and spelling rules for special values.
	if ((digits != last && (*digits == 'n' || *digits == 'N' || *digits == 'i' || *digits == 'I')) ||
		(format != std::chars_format::general && format != std::chars_format::fixed)) {
		result = std::from_chars(first, last, value, format);
	}
	else {
		auto const parsed = fast_float::from_chars(first, last, value, format == std::chars_format::fixed
			? fast_float::chars_format::fixed : fast_float::chars_format::general);
		result = {.ptr = parsed.ptr, .ec = parsed.ec};
	}
	if (result.ec == std::errc{}) {
		out = value;
	}
	return result;
}

bool try_parse(View text, double *out) {
	if (Consume(text, '+') && text.starts_with('-')) return false;
	if (text.empty()) return false;
	auto const *first = text.data();
	auto const *last = first + text.size();
	// ASS drawing coordinates are usually integers. Preserve the sign of -0.
	int integer;
	auto const parsed = std::from_chars(first, last, integer);
	if (parsed.ec == std::errc{} && parsed.ptr == last) {
		*out = integer == 0 && text.starts_with('-') ? -0.0 : static_cast<double>(integer);
		return true;
	}
	double value;
	auto const result = try_parse(first, last, value);
	if (result.ec != std::errc{} || result.ptr != last) return false;
	*out = value;
	return true;
}
bool try_parse(View text, int *out) {
	int value = 0;
	if (!Integer(text, value) || !text.empty()) return false;
	*out = value;
	return true;
}
}
