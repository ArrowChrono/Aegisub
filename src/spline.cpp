// Copyright (c) 2007, Rodrigo Braz Monteiro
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

/// @file spline.cpp
/// @brief Manage vector drawings for visual typesetting tools
/// @ingroup visual_ts
///

#include "spline.h"

#include <libaegisub/util.h>

#include <array>
#include <charconv>
#include <limits>
#include <ranges>
#include <stdexcept>

namespace aegisub::visual_vector_clip {
using namespace agi::ass::drawing;
Vector2D ClipCoordinates::ToScript(Vector2D point, int scale) const {
	return (point - video_position) * script_size / video_size * spline_detail::GetScaleFactor(scale);
}
std::string ClipCoordinates::Encode(PathData const& path, int scale) const {
	std::string result;
	result.reserve(path.commands.size() * 10);
	auto append = [&](Point point) {
		auto script = ToScript({static_cast<float>(point.x), static_cast<float>(point.y)}, scale);
		for (float value : {script.X(), script.Y()}) {
			if (!(value >= std::numeric_limits<int>::min() && static_cast<double>(value) <= std::numeric_limits<int>::max())) throw std::invalid_argument("Invalid clip coordinate");
			char buffer[std::numeric_limits<int>::digits10 + 2];
			auto end = std::to_chars(buffer, std::end(buffer), static_cast<int>(value));
			result.append(buffer, end.ptr);
			result += ' ';
		}
	};
	char last = 0;
	for (auto const& cmd : path.commands) {
		char verb;
		switch (cmd.verb) {
			case PathVerb::MoveTo: verb = 'm'; break;
			case PathVerb::LineTo: verb = 'l'; break;
			case PathVerb::CubicTo: verb = 'b'; break;
			default: throw std::invalid_argument("Unsupported clip command");
		}
		if (last != verb) {
			result += verb;
			result += ' ';
			last = verb;
		}
		append(cmd.p1);
		if (verb == 'b') {
			append(cmd.p2);
			append(cmd.p3);
		}
	}
	return result;
}
void ClipDecoder::AppendAssGroup(char command, std::span<float const, 6> values) {
	auto point = [&](size_t i) {
		auto p = Vector2D(values[i], values[i + 1]) / spline_detail::GetScaleFactor(scale) * coordinates.video_size / coordinates.script_size + coordinates.video_position;
		return Point{.x = p.X(), .y = p.Y()};
	};
	if (command != 'm' && path.empty()) path.commands.push_back({.verb = PathVerb::MoveTo});
	if (command == 'b')
		path.commands.push_back({.verb = PathVerb::CubicTo, .p1 = point(0), .p2 = point(2), .p3 = point(4)});
	else
		path.commands.push_back({.verb = command == 'm' ? PathVerb::MoveTo : PathVerb::LineTo, .p1 = point(0)});
}
void ClipDecoder::DecodeFromAss(std::string_view str) {
	path.commands.clear();
	std::array<float, 6> stack;
	size_t count = 0;
	char command = 'm';
	for (auto token : std::views::split(str, ' ')) {
		if (token.empty()) continue;
		// Only a single non-digit resets the permissive decoder's partial group.
		if (token.size() == 1 && (token[0] < '0' || token[0] > '9')) {
			command = token[0];
			count = 0;
			continue;
		}
		if (command != 'm' && command != 'l' && command != 'b') continue;
		double n;
		if (!agi::util::try_parse(std::string_view(token.begin(), token.end()), &n)) continue;
		stack[count++] = static_cast<float>(n);
		if (count < (command == 'b' ? 6u : 2u)) continue;
		AppendAssGroup(command, stack);
		count = 0;
	}
}

}
