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

#pragma once

#include "spline_curve.h"
#include <libaegisub/ass/drawing.h>

#include <bit>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace spline_detail {
struct ClosingSegment {
	std::size_t first;
	std::size_t last;
};

constexpr int32_t GetScaleFactor(int raw_scale) {
	auto const shift = (static_cast<uint32_t>(raw_scale) - 1u) & 31u;
	return std::bit_cast<int32_t>(uint32_t{1} << shift);
}

/// Returns curves.size() in curve_index when the implicit closing segment wins.
template <class Curves>
bool FindClosestParametricPoint(
	Curves const& curves,
	Vector2D reference,
	std::size_t& curve_index,
	float& t,
	Vector2D& point,
	std::optional<ClosingSegment> *closing = nullptr) {
	curve_index = 0;
	if (closing)
		closing->reset();
	if (curves.empty())
		return false;

	float closest = std::numeric_limits<float>::infinity();
	bool found = false;
	auto consider = [&](SplineCurve const& curve, std::size_t candidate_index,
						std::optional<ClosingSegment> candidate_closing = std::nullopt) {
		float const candidate_t = curve.GetClosestParam(reference);
		Vector2D const candidate_point = curve.GetPoint(candidate_t);
		float const distance = (candidate_point - reference).SquareLen();
		if (distance < closest) {
			closest = distance;
			curve_index = candidate_index;
			t = candidate_t;
			point = candidate_point;
			if (closing)
				*closing = candidate_closing;
			found = true;
		}
	};

	for (std::size_t index = 0; index < curves.size(); ++index)
		consider(curves[index], index);

	std::size_t first = 0;
	for (std::size_t next = 1; next <= curves.size(); ++next) {
		if (next != curves.size() && curves[next].type != SplineCurve::POINT)
			continue;
		SplineCurve const closing_curve(curves[next - 1].EndPoint(), curves[first].p1);
		consider(closing_curve, curves.size(), ClosingSegment{first, next - 1});
		first = next;
	}
	return found;
}

inline bool FindClosestParametricPoint(std::span<SplineCurve const> curves, Vector2D reference,
									   std::size_t& index, float& t, Vector2D& point, std::optional<ClosingSegment> *closing = nullptr) {
	return FindClosestParametricPoint<decltype(curves)>(curves, reference, index, t, point, closing);
}
}

namespace aegisub::visual_vector_clip {
// Compatibility boundary for the legacy clip grammar. The editor owns screen
// coordinates, while ASS stores scaled coordinates truncated toward zero.
struct ClipCoordinates {
	Vector2D video_position{0, 0};
	Vector2D video_size{1, 1};
	Vector2D script_size{1, 1};
	Vector2D ToScript(Vector2D point, int scale) const;
	std::string Encode(agi::ass::drawing::PathData const& path, int scale) const;
};
struct ClipDecoder {
	ClipCoordinates coordinates;
	int scale = 1;
	agi::ass::drawing::PathData path;
	void AppendAssGroup(char command, std::span<float const, 6> values);
	void DecodeFromAss(std::string_view text);
};
}
