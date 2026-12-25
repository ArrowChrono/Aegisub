#pragma once

#include <cmath>

namespace aegisub::video_analysis {
// Weighted intensity pairs from aligned reference and target pixels.
struct PhotometricMoments {
	double count = 0, t = 0, v = 0, tt = 0, tv = 0, vv = 0;
	void Add(double a, double b, double weight = 1) {
		count += weight;
		t += weight * a;
		v += weight * b;
		tt += weight * a * a;
		tv += weight * a * b;
		vv += weight * b * b;
	}
	// Scaled by the total weight to keep the correlation test division-free.
	[[nodiscard]] double ReferenceEnergy() const { return count * tt - t * t; }
	[[nodiscard]] double TargetEnergy() const { return count * vv - v * v; }
	[[nodiscard]] double Covariance() const { return count * tv - t * v; }
	// Callers enforce their own minimum texture and gain limits.
	[[nodiscard]] double Gain() const { return Covariance() / ReferenceEnergy(); }
	[[nodiscard]] double Correlation() const {
		double const variance = ReferenceEnergy() * TargetEnergy();
		return variance > 1e-9 ? Covariance() / std::sqrt(variance) : 0;
	}
};
} // namespace aegisub::video_analysis
