#pragma once

#include "vector2d.h"

#include <cmath>

namespace aegisub::visual_transform {
constexpr float DegreesPerRadian = 180.f / 3.1415926536f;

inline float RotationAnchor(float angle, Vector2D origin, Vector2D pointer) {
	return angle + (origin - pointer).Angle() * DegreesPerRadian;
}

inline float RotateZ(float anchor, Vector2D origin, Vector2D pointer, bool snap) {
	float angle = anchor - (origin - pointer).Angle() * DegreesPerRadian;
	if (snap)
		angle = std::floor(angle / 30.f + .5f) * 30.f;
	return std::fmod(angle + 360.f, 360.f);
}

}
