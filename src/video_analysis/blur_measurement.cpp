#include "blur_measurement.h"
#include "photometric_moments.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace aegisub::video_analysis {
namespace {
constexpr int side = 64;
Patch Gaussian(Patch const& source, double sigma) {
	int radius = static_cast<int>(std::ceil(3 * sigma));
	std::vector<double> kernel;
	for (int i = -radius; i <= radius; i++) kernel.push_back(std::exp(-.5 * i * i / (sigma * sigma)));
	auto total = std::accumulate(kernel.begin(), kernel.end(), 0.);
	Patch input = source, output{};
	for (int pass = 0; pass < 2; pass++) {
		for (int y = 0; y < side; y++)
			for (int x = 0; x < side; x++) {
				double sum = 0;
				for (int i = -radius; i <= radius; i++) sum += kernel[i + radius] * input[y * side + std::clamp(x + i, 0, side - 1)];
				output[x * side + y] = static_cast<float>(sum / total);
			}
		input = output;
	}
	return input;
}
// Profiling out positive gain and DC offset gives the unexplained fraction of variance.
double Loss(PhotometricMoments const& fit) {
	if (fit.ReferenceEnergy() < fit.count * fit.count || fit.TargetEnergy() < fit.count * fit.count) return 1;
	if (fit.Gain() < .08 || fit.Gain() > 4) return 1;
	double const correlation = fit.Correlation();
	return std::max(0., 1 - correlation * correlation);
}
double Cubic(double a, double b, double c, double d, double t) { return b + .5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a))); }
template<typename T>
double Interpolate(T const* p, int stride, double u, double v) {
	if (u == 0 && v == 0) return *p;
	auto row = [&](int k) {
		auto q = p + static_cast<std::ptrdiff_t>(k) * stride;
		return Cubic(q[-1], q[0], q[1], q[2], u);
	};
	return Cubic(row(-1), row(0), row(1), row(2), v);
}
struct Match {
	double x = 0, y = 0, loss = 1, gain = 0;
	std::array<double, 4> blocks{};
};
Match Compare(Patch const& ref, Patch const& target, double dx, double dy) {
	// Resample the reference. Interpolating the observation would itself add
	// apparent defocus to every fractional translation.
	int ix = static_cast<int>(std::floor(-dx)), iy = static_cast<int>(std::floor(-dy));
	double u = -dx - ix, v = -dy - iy;
	PhotometricMoments all, blocks[4];
	for (int y = 16; y < 48; y++)
		for (int x = 16; x < 48; x++) {
			auto p = ref.data() + (y + iy) * side + x + ix;
			double b = target[y * side + x], a = Interpolate(p, side, u, v);
			all.Add(a, b);
			blocks[2 * (y >= 32) + (x >= 32)].Add(a, b);
		}
	Match result{.x = dx, .y = dy, .loss = Loss(all)};
	if (result.loss < 1) result.gain = all.Gain();
	for (int i = 0; i < 4; i++) result.blocks[i] = Loss(blocks[i]);
	return result;
}
}
// Keep the observed pixels on the integer grid. Reference::Measure accounts
// for subpixel displacement without introducing interpolation blur.
Patch FocusPatch(GrayView image, int x, int y) {
	Patch patch;
	for (int row = 0; row < 64; ++row) {
		auto const *pixels = image.data + static_cast<std::ptrdiff_t>(y + row) * image.stride + x;
		std::copy_n(pixels, 64, patch.begin() + row * 64);
	}
	return patch;
}

Fit Reference::MeasureSimilarity(GrayView image, double cx, double cy, double a, double b) const {
	// Compare reads only the central 32x32 target. Cubic sampling avoids
	// measuring bilinear interpolation as defocus on fractional motion.
	Patch patch{};
	for (int y = 16; y < 48; ++y) {
		for (int x = 16; x < 48; ++x) {
			double const u = cx + a * (x - 31.5) - b * (y - 31.5);
			double const v = cy + b * (x - 31.5) + a * (y - 31.5);
			if (!(u >= 1 && v >= 1 && u < image.width - 2 && v < image.height - 2))
				return {.width = 0, .failure = Failure::Outside};
			auto const ix = static_cast<int>(u), iy = static_cast<int>(v);
			auto const* p = image.data + static_cast<std::ptrdiff_t>(iy) * image.stride + ix;
			patch[y * side + x] = static_cast<float>(Interpolate(p, image.stride, u - ix, v - iy));
		}
	}
	auto fit = Measure(patch);
	// Cubic reconstruction of a sharp fractional warp can still win the
	// 0.4-pixel bin. Require a wider peak before reporting optical blur.
	fit.width = fit.width <= .4 ? 0 : fit.width * std::hypot(a, b);
	return fit;
}

Reference::Reference(Patch const& patch) {
	double energy = 0, high = 0;
	PhotometricMoments stats;
	for (int y = 16; y < 48; y++)
		for (int x = 16; x < 48; x++) {
			int i = y * side + x;
			stats.Add(patch[i], patch[i]);
			energy += std::pow(patch[i + 1] - patch[i], 2) + std::pow(patch[i + side] - patch[i], 2);
			high += std::pow(4 * patch[i] - patch[i + 1] - patch[i - 1] - patch[i + side] - patch[i - side], 2);
		}
	if (stats.ReferenceEnergy() < 36 * stats.count * stats.count || energy < 4 * stats.count || high < .35 * energy) throw std::invalid_argument("weak_reference");
	templates.push_back(patch);
	for (int i = 1; i <= 21; i++) templates.push_back(Gaussian(patch, i * .2));
	if (Compare(templates[0], templates[6], 0, 0).loss < .01) throw std::invalid_argument("ambiguous_reference");
}
Fit Reference::Measure(Patch const& patch) const {
	Match best;
	// Register at several scales so defocus does not displace a fine-detail peak.
	int seed = 0;
	for (int i : {0, 6, 14, 20})
		for (int y = -4; y <= 4; y++)
			for (int x = -4; x <= 4; x++) {
				auto hit = Compare(templates[i], patch, x, y);
				if (hit.loss < best.loss) {
					best = hit;
					seed = i;
				}
			}
	if (best.loss > .55) return {.width = 0, .failure = Failure::Mismatch};
	for (double step : {.5, .25, .125, .0625}) {
		auto origin = best;
		for (int y = -1; y <= 1; y++)
			for (int x = -1; x <= 1; x++) {
				auto hit = Compare(templates[seed], patch, origin.x + x * step, origin.y + y * step);
				if (hit.loss < best.loss) best = hit;
			}
	}
	std::vector<Match> matches;
	matches.reserve(templates.size());
	for (auto const& image : templates) matches.push_back(Compare(image, patch, best.x, best.y));
	auto peak = std::ranges::min_element(matches, {}, &Match::loss);
	auto index = peak - matches.begin();
	if (peak->loss > .16) return {.width = 0, .failure = Failure::Mismatch};
	if (peak + 1 == matches.end() || peak->loss > .07) return {.width = 0, .failure = Failure::Weak};
	int votes = 0;
	for (int k = 0; k < 4; k++) {
		auto block = std::ranges::min_element(matches, {}, [&](Match const& m) { return m.blocks[k]; });
		if (block->blocks[k] < .1 && std::abs(block - peak) <= 2) votes++;
	}
	if (votes < 3) return {.width = 0, .failure = Failure::Weak};
	for (auto it = matches.begin(); it != matches.end(); ++it)
		if (std::abs(it - peak) >= 3 && it->loss - peak->loss < .0004 + .04 * peak->loss) return {.width = 0, .failure = Failure::Weak};
	// A broader template must explain substantially more than the residual
	// noise floor. Compression alone can otherwise win the first nonzero bin.
	bool sharp = index <= 1 || matches.front().loss <= 1.5 * peak->loss;
	return {.width = sharp ? 0. : index * .2, .dx = best.x, .dy = best.y, .gain = sharp ? matches.front().gain : peak->gain};
}
}
