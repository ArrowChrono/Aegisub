#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace aegisub::audio_spectrum {
constexpr int NormalizeRangeDb(std::int64_t range) noexcept {
	return range == 50 || range == 65 || range == 80 ? static_cast<int>(range) : 65;
}

inline double NormalizeGainDb(double gain) noexcept {
	return std::isnan(gain) ? 12.0 : std::clamp(gain, -24.0, 36.0);
}
}
