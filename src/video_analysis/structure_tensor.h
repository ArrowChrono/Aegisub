#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace aegisub::video_analysis {

// Sum of gradient outer products over the caller's sampling domain.
class StructureTensor {
	double xx = 0, xy = 0, yy = 0;
	std::size_t count = 0;

	public:
	void Add(double gx, double gy) {
		xx += gx * gx;
		xy += gx * gy;
		yy += gy * gy;
		++count;
	}

	[[nodiscard]] double MeanSquaredGradient() const {
		return count ? (xx + yy) / static_cast<double>(count) : 0;
	}

	[[nodiscard]] double EigenvalueRatio() const {
		double const difference = std::hypot(xx - yy, 2 * xy);
		return xx + yy > 0 ? std::max(0., xx + yy - difference) / (xx + yy + difference) : 0;
	}
};
} // namespace aegisub::video_analysis
