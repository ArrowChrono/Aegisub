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

Spline::Spline(CoordinateSystem coordinates) : coordinates(coordinates) {}

void Spline::SetCoordinateSystem(CoordinateSystem value) {
	coordinates = value;
}

Vector2D Spline::ToScript(Vector2D vec) const {
	return (vec - coordinates.video_position) * coordinates.script_size / coordinates.video_size * scale;
}

Vector2D Spline::FromScript(Vector2D vec) const {
	return (vec / scale * coordinates.video_size / coordinates.script_size) + coordinates.video_position;
}

void Spline::SetScale(int new_scale) {
	raw_scale = new_scale;
	scale = spline_detail::GetScaleFactor(raw_scale);
}

std::string Spline::EncodeToAss() const {
	std::string result;
	result.reserve(size() * 10);
	auto append_point = [&](Vector2D point) {
		auto const script = ToScript(point);
		// Allow one extra digit and the minus sign for each signed integer.
		char buffer[2 * (std::numeric_limits<int>::digits10 + 2) + 1];
		auto const end = std::end(buffer);
		auto const x = std::to_chars(buffer, end, static_cast<int>(script.X()));
		*x.ptr = ' ';
		auto const y = std::to_chars(x.ptr + 1, end, static_cast<int>(script.Y()));
		result.append(buffer, y.ptr);
	};
	char last = 0;

	for (auto const& pt : *this) {
		switch (pt.type) {
			case SplineCurve::POINT:
				if (last != 'm') {
					result += "m ";
					last = 'm';
				}
				append_point(pt.p1);
				break;

			case SplineCurve::LINE:
				if (last != 'l') {
					result += "l ";
					last = 'l';
				}
				append_point(pt.p2);
				break;

			case SplineCurve::BICUBIC:
				if (last != 'b') {
					result += "b ";
					last = 'b';
				}
				append_point(pt.p2);
				result += ' ';
				append_point(pt.p3);
				result += ' ';
				append_point(pt.p4);
				break;

			default: break;
		}
		result += " ";
	}
	return result;
}

void Spline::AppendAssGroup(char command, std::span<float const, 6> values) {
	auto point = [&](size_t i) { return FromScript(Vector2D(values[i], values[i + 1])); };
	if (command == 'm') {
		push_back(point(0));
		return;
	}
	if (empty()) push_back(Vector2D(0, 0));
	auto const start = back().EndPoint();
	if (command == 'l')
		emplace_back(start, point(0));
	else
		emplace_back(start, point(0), point(2), point(4));
}

void Spline::DecodeFromAss(std::string_view str) {
	clear();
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

void Spline::MovePoint(iterator curve,int point,Vector2D pos) {
	auto prev = std::prev(curve, curve != begin());
	auto next = std::next(curve);
	if (next != end() && next->type == SplineCurve::POINT)
		next = end();

	// Modify
	if (point == 0) {
		curve->p1 = pos;
		if (curve != begin() && curve->type != SplineCurve::POINT)
			prev->EndPoint() = pos;
		if (next != end() && curve->type == SplineCurve::POINT)
			next->p1 = pos;
	}
	else if (point == 1) {
		curve->p2 = pos;
		if (next != end() && curve->type == SplineCurve::LINE)
			next->p1 = pos;
	}
	else if (point == 2) {
		curve->p3 = pos;
	}
	else if (point == 3) {
		curve->p4 = pos;
		if (next != end())
			next->p1 = pos;
	}
}

std::vector<float> Spline::GetPointList(std::vector<int>& first, std::vector<int>& count) const {
	first.clear();
	count.clear();

	std::vector<float> points;
	points.reserve((size() + 1) * 2);
	int curCount = 0;

	// Generate points for each curve
	for (auto const& elem : *this) {
		if (elem.type == SplineCurve::POINT) {
			if (curCount > 0)
				count.push_back(curCount);

			// start new path
			first.push_back(points.size() / 2);
			curCount = 0;
		}
		curCount += elem.GetPoints(points);
	}

	count.push_back(curCount);
	return points;
}

std::vector<float> Spline::GetPointList(const_iterator curve) const {
	std::vector<float> points;
	if (curve == end()) return points;
	switch (curve->type) {
		case SplineCurve::LINE:
			points.push_back(curve->p1.X());
			points.push_back(curve->p1.Y());
			points.push_back(curve->p2.X());
			points.push_back(curve->p2.Y());
			break;

		case SplineCurve::BICUBIC:
			curve->GetPoints(points);
			break;

		default: break;
	}
	return points;
}

bool Spline::FindClosestParametricPoint(Vector2D reference, std::size_t& curve_index,
										float& t, Vector2D& point, std::optional<spline_detail::ClosingSegment> *closing) const {
	return spline_detail::FindClosestParametricPoint(
		std::span<SplineCurve const>(data(), size()), reference, curve_index, t, point, closing);
}

void Spline::GetClosestParametricPoint(Vector2D reference, iterator& curve, float& t, Vector2D& pt,
									   std::optional<spline_detail::ClosingSegment> *closing) {
	curve = end();
	t = 0.f;
	if (closing)
		closing->reset();
	if (empty()) return;

	size_t idx = 0;
	size_t const curve_count = size();
	FindClosestParametricPoint(reference, idx, t, pt, closing);
	curve = idx == curve_count ? end() : begin() + idx;
}

Vector2D Spline::GetClosestPoint(Vector2D reference) {
	iterator curve;
	float t;
	Vector2D point;
	GetClosestParametricPoint(reference, curve, t, point);
	return point;
}

void Spline::Smooth(float smooth) {
	// See if there are enough curves
	if (size() < 3) return;

	// Smooth curve
	for (auto cur = begin(); cur != end(); ++cur) {
		auto prev_curve = prev(cur != begin() ? cur : end());
		auto next_curve = next(cur);
		if (next_curve == end())
			next_curve = begin();

		cur->Smooth(prev_curve->p1, next_curve->EndPoint(), smooth);
	}
}
