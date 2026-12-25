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
inline bool FindClosestParametricPoint(
	std::span<SplineCurve const> curves,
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
}

class Spline final : private std::vector<SplineCurve> {
	public:
	struct CoordinateSystem {
		Vector2D video_position{0, 0};
		Vector2D video_size{1, 1};
		Vector2D script_size{1, 1};
	};

	private:
	CoordinateSystem coordinates;
	int scale = 1;
	int raw_scale = 1;
	Vector2D FromScript(Vector2D vec) const;

public:
Spline() = default;
explicit Spline(CoordinateSystem coordinates);
void SetCoordinateSystem(CoordinateSystem coordinates);
Vector2D ToScript(Vector2D vec) const;

	/// Encode to an ASS vector drawing
std::string EncodeToAss() const;

	/// Decode an ASS vector drawing
void DecodeFromAss(std::string_view str);
	/// Append one complete m, l or b group in drawing coordinates.
void AppendAssGroup(char command, std::span<float const, 6> values);

	/// Set the scale
	/// @param new_scale Power-of-two to scale coordinates by
void SetScale(int new_scale);
	/// Get the current scale
int GetScale() const { return raw_scale; }

	/// @brief Moves a specific point in the spline
	/// @param curve Curve which the point is in
	/// @param point Index in the curve
	/// @param pos New position
void MovePoint(iterator curve, int point, Vector2D pos);

	/// Smooth the spline
void Smooth(float smooth = 1.0f);

	/// Gets a list of points in the curve
std::vector<float> GetPointList(std::vector<int>& first, std::vector<int>& count) const;
	/// Gets a list of points in the curve
std::vector<float> GetPointList(const_iterator curve) const;

bool FindClosestParametricPoint(Vector2D reference, std::size_t& curve_index,
								float& t, Vector2D& point, std::optional<spline_detail::ClosingSegment> *closing = nullptr) const;
	/// Get t value and curve of the point closest to reference
void GetClosestParametricPoint(Vector2D reference, iterator& curve, float& t, Vector2D& point,
							   std::optional<spline_detail::ClosingSegment> *closing = nullptr);
	/// Get closest point on the curve to reference
Vector2D GetClosestPoint(Vector2D reference);
Vector2D GetClosestControlPoint(Vector2D reference);

using std::vector<SplineCurve>::value_type;
using std::vector<SplineCurve>::pointer;
using std::vector<SplineCurve>::reference;
using std::vector<SplineCurve>::const_reference;
using std::vector<SplineCurve>::size_type;
using std::vector<SplineCurve>::difference_type;
using std::vector<SplineCurve>::iterator;
using std::vector<SplineCurve>::const_iterator;
using std::vector<SplineCurve>::reverse_iterator;
using std::vector<SplineCurve>::const_reverse_iterator;

using std::vector<SplineCurve>::back;
using std::vector<SplineCurve>::begin;
using std::vector<SplineCurve>::clear;
using std::vector<SplineCurve>::emplace_back;
using std::vector<SplineCurve>::empty;
using std::vector<SplineCurve>::end;
using std::vector<SplineCurve>::erase;
using std::vector<SplineCurve>::front;
using std::vector<SplineCurve>::insert;
using std::vector<SplineCurve>::operator[];
using std::vector<SplineCurve>::pop_back;
using std::vector<SplineCurve>::push_back;
using std::vector<SplineCurve>::rbegin;
using std::vector<SplineCurve>::rend;
using std::vector<SplineCurve>::size;
};
