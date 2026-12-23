#include "ramp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace aegisub::align_video {
namespace {
struct Sums {
	double w = 0, t = 0, tt = 0, y = 0, ty = 0, yy = 0;
	Sums operator-(Sums const& b) const { return {.w = w - b.w, .t = t - b.t, .tt = tt - b.tt, .y = y - b.y, .ty = ty - b.ty, .yy = yy - b.yy}; }
	[[nodiscard]] double squared(double slope, double intercept) const {
		return yy + slope * slope * tt + intercept * intercept * w + 2 * (slope * intercept * t - slope * ty - intercept * y);
	}
};
double Huber(double error) {
	auto e = std::abs(error);
	return e <= .1 ? e * e : .2 * (e - .05);
}
}
Ramp FitRamp(std::span<Observation const> samples, int plateau, std::function<bool()> const& cancelled) {
	int n = static_cast<int>(samples.size()), last = n - plateau;
	if (plateau < 2 || last < 3) return {};
	std::vector<Sums> prefix(n + 1);
	double cut = 0;
	for (int i = 0; i < n; ++i) {
		auto [t, y, w] = samples[i];
		if (w < 0 || (i && t <= samples[i - 1].ms) || (i >= last && (!w || std::abs(y - 1) > .12))) return {};
		auto& p = prefix[i + 1];
		p = prefix[i];
		p.w += w;
		p.t += w * t;
		p.tt += w * t * t;
		p.y += w * y;
		p.ty += w * t * y;
		p.yy += w * y * y;
		cut += w * Huber(1 - y);
	}
	double weight = prefix.back().w;
	if (weight <= 0) return {};
	// A cut may have one exposure straddling it. The mixed sample has a free level in [0,1].
	double hard = cut;
	for (auto [t, y, w] : samples) {
		cut -= w * Huber(1 - y);
		hard = std::min(hard, cut + w * Huber(y - std::clamp(y, 0., 1.)));
		cut += w * Huber(y);
	}
	hard /= weight;
	if (hard < 1e-8) return {};
	struct Candidate {
		double loss = std::numeric_limits<double>::infinity();
		int a = -1, b = -1;
	};
	std::array<Candidate, 8> seeds;
	for (int a = 0; a + 3 <= last; ++a) {
		if (cancelled && cancelled()) return {};
		for (int b = a + 3; b <= last; ++b) {
			double slope = 1 / (samples[b].ms - samples[a].ms);
			double loss = prefix[a].yy + (prefix[b] - prefix[a]).squared(slope, -samples[a].ms * slope) + (prefix.back() - prefix[b]).squared(0, 1);
			auto& seed = seeds[static_cast<size_t>(a) * seeds.size() / last];
			if (loss < seed.loss) seed = {.loss = loss, .a = a, .b = b};
		}
	}
	Candidate best;
	for (auto seed : seeds) {
		if (seed.a < 0) continue;
		if (cancelled && cancelled()) return {};
		for (int a = std::max(0, seed.a - 2); a <= seed.a + 2; ++a)
			for (int b = std::max(a + 3, seed.b - 2); b <= std::min(last, seed.b + 2); ++b) {
				double loss = 0;
				for (auto [t, y, w] : samples) {
					double predicted = std::clamp((t - samples[a].ms) / (samples[b].ms - samples[a].ms), 0., 1.);
					loss += w * Huber(y - predicted);
				}
				loss /= weight;
				if (loss < best.loss) best = {.loss = loss, .a = a, .b = b};
			}
	}
	if (best.loss >= .8 * hard || best.loss > .015) return {};
	int visible = -1, intermediate = 0;
	for (int i = best.a + 1; i < best.b; ++i) {
		auto s = samples[i];
		if (s.weight && s.level > .015 && s.level < .985) {
			if (visible < 0) visible = i;
			++intermediate;
		}
	}
	if (intermediate < 2) return {};
	return {.visible = visible, .zero = best.a, .full = best.b, .confidence = 1 - best.loss / hard};
}
}
