#include "visibility.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <vector>

namespace aegisub::video_analysis {
namespace {

double Median(std::span<double const> values) {
	if (values.empty())
		return 0.0;

	std::array<double, 96> local{};
	std::vector<double> dynamic;
	std::span<double> sorted;
	if (values.size() <= local.size()) {
		std::copy(values.begin(), values.end(), local.begin());
		sorted = std::span<double>(local).first(values.size());
	}
	else {
		dynamic.assign(values.begin(), values.end());
		sorted = dynamic;
	}
	auto const middle = sorted.begin() + sorted.size() / 2;
	std::nth_element(sorted.begin(), middle, sorted.end());
	double result = *middle;
	if (sorted.size() % 2 == 0) {
		auto const lower = std::max_element(sorted.begin(), middle);
		result = (*lower + result) * 0.5;
	}
	return result;
}

double Huber(double residual, double delta) {
	double const magnitude = std::abs(residual);
	return magnitude <= delta
			   ? 0.5 * residual * residual
			   : delta * (magnitude - 0.5 * delta);
}

double ModelLoss(
	std::span<double const> values,
	int start,
	int end,
	double gamma,
	std::span<double const> powers,
	double delta) {
	double loss = 0.0;
	for (int i = 0; i < static_cast<int>(values.size()); ++i) {
		double predicted = 0.0;
		if (i >= end)
			predicted = 1.0;
		else if (i > start) {
			double const position = static_cast<double>(i - start) / (end - start);
			predicted = powers.empty() ? std::pow(position, gamma) : powers[i - start - 1];
		}
		loss += Huber(values[i] - predicted, delta);
	}
	return loss / values.size();
}

// Both fitters compare against a cut. Timed exposures can straddle the cut,
// while frame-indexed visibility samples use a step between two frames.
double CutLoss(std::span<FadeObservation const> samples, double delta, bool mixed_exposure) {
	double cut = 0, weight = 0;
	for (auto const& sample : samples) {
		cut += sample.weight * Huber(1 - sample.level, delta);
		weight += sample.weight;
	}
	double best = cut;
	for (auto const& sample : samples) {
		double const y = sample.level;
		cut -= sample.weight * Huber(1 - y, delta);
		if (mixed_exposure)
			best = std::min(best, cut + sample.weight * Huber(y - std::clamp(y, 0., 1.), delta));
		cut += sample.weight * Huber(y, delta);
		if (!mixed_exposure) best = std::min(best, cut);
	}
	return best / weight;
}

struct Sums {
	double w = 0, t = 0, tt = 0, y = 0, ty = 0, yy = 0;
	Sums operator-(Sums const& b) const { return {.w = w - b.w, .t = t - b.t, .tt = tt - b.tt, .y = y - b.y, .ty = ty - b.ty, .yy = yy - b.yy}; }
	[[nodiscard]] double squared(double slope, double intercept) const {
		return yy + slope * slope * tt + intercept * intercept * w + 2 * (slope * intercept * t - slope * ty - intercept * y);
	}
};
} // namespace

FadeRamp FitRamp(std::span<FadeObservation const> samples, int plateau, std::function<bool()> const& cancelled) {
	int n = static_cast<int>(samples.size()), last = n - plateau;
	if (plateau < 2 || last < 3) return {};
	std::vector<Sums> prefix(n + 1);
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
	}
	double weight = prefix.back().w;
	if (weight <= 0) return {};
	// Weighted ramp thresholds use twice the conventional Huber loss.
	double const hard = 2 * CutLoss(samples, .1, true);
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
					loss += w * 2 * Huber(y - predicted, .1);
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

CurveFit FitVisibilityCurve(std::span<double const> samples, int plateau_samples) {
	CurveFit result;
	int const count = static_cast<int>(samples.size());
	if (plateau_samples < 2 || count < plateau_samples + 3)
		return result;

	int const outside_count = count - plateau_samples;
	int const baseline_count = std::min(3, outside_count);
	std::vector<double> outside_samples(
		samples.begin(), samples.begin() + outside_count);
	double off = *std::min_element(outside_samples.begin(), outside_samples.end());
	// When the scan reaches a real transparent plateau, use a small median to
	// suppress isolated readback noise. For short fades the first samples can
	// already be on the ramp, so retain the lower envelope instead.
	if (outside_count >= 5) {
		std::vector<double> leading(outside_samples.begin(), outside_samples.begin() + 5);
		std::sort(leading.begin(), leading.end());
		if (leading.back() - leading.front() <= 0.12)
			off = Median(std::span<double const>(leading));
	}
	double const on = Median(samples.last(plateau_samples));
	double const scale = on - off;
	if (scale <= 0.08 || off > 0.35)
		return result;

	std::vector<double> normalized;
	normalized.reserve(samples.size());
	for (double value : samples)
		normalized.push_back(std::clamp((value - off) / scale, -0.5, 1.5));

	std::vector<double> baseline_deviation;
	baseline_deviation.reserve(baseline_count);
	for (int i = 0; i < baseline_count; ++i)
		baseline_deviation.push_back(std::abs(normalized[i]));
	double const noise = 1.4826 * Median(baseline_deviation);
	if (noise > 0.50)
		return result;

	double const delta = std::clamp(3.0 * noise, 0.10, 0.25);
	std::vector<FadeObservation> observations;
	observations.reserve(normalized.size());
	for (int i = 0; i < count; ++i) observations.push_back({.ms = static_cast<double>(i), .level = normalized[i]});
	double const hard_loss = CutLoss(observations, delta, false);

	constexpr double gammas[] = {0.5, 0.75, 1.0, 1.4, 2.0};
	// Cover the scanner's bounded fade window without quadratic allocation
	// growth for callers supplying longer curves. Longer ramps use pow below.
	int const cached_length = std::min(outside_count, 240);
	std::vector<double> powers;
	powers.reserve(std::size(gammas) * cached_length * (cached_length - 1) / 2);
	for (int length = 2; length <= cached_length; ++length) {
		for (double gamma : gammas) {
			for (int position = 1; position < length; ++position)
				powers.push_back(std::pow(static_cast<double>(position) / length, gamma));
		}
	}

	double best_loss = 1e30;
	int best_start = -1;
	int best_end = -1;
	for (int end = 2; end <= outside_count; ++end) {
		for (int start = 0; start + 2 <= end; ++start) {
			int const length = end - start;
			for (size_t gamma_index = 0; gamma_index < std::size(gammas); ++gamma_index) {
				std::span<double const> model;
				if (length <= cached_length) {
					size_t const offset = std::size(gammas) * (length - 1) * (length - 2) / 2 + gamma_index * (length - 1);
					model = std::span<double const>(powers).subspan(offset, length - 1);
				}
				// Normalize both terms over the sampled window. Otherwise adding
				// transparent confirmation frames penalizes the same fade more.
				double const loss = ModelLoss(normalized, start, end, gammas[gamma_index], model, delta) + 0.0005 * length / count;
				if (loss < best_loss) {
					best_loss = loss;
					best_start = start;
					best_end = end;
				}
			}
		}
	}

	double const improvement = hard_loss - best_loss;
	double const relative_improvement = improvement / std::max(hard_loss, 1e-9);
	if (best_start < 0 || best_end - best_start < 2 || improvement < std::max(0.004, noise * noise * 0.2) || relative_improvement < 0.20)
		return result;

	// The fitted zero point is deliberately tolerant of compression noise and
	// can sit inside the transparent lead-in. Report the first persistently
	// visible sample instead, which is the frame the aligned line should begin
	// on. The final plateau is supplied by the caller only after it has been
	// explicitly confirmed, so its first sample is the fade completion point.
	double const visible_threshold = std::clamp(3.0 * noise, 0.01, 0.10);
	int first_visible = -1;
	// Earlier background edges can briefly resemble the foreground. The
	// fitted onset constrains the search to the ramp that reaches the anchor.
	for (int i = best_start; i < outside_count; ++i) {
		if (normalized[i] < visible_threshold)
			continue;
		bool const persists = (i + 1 < count && normalized[i + 1] >= visible_threshold) || (i + 2 < count && normalized[i + 2] >= visible_threshold);
		if (persists) {
			first_visible = i;
			break;
		}
	}
	if (first_visible < 0 || outside_count - first_visible < 2)
		return result;
	// A robust model can place its zero point just inside a faint ramp. Keep
	// up to two earlier visible samples only when they connect to that ramp;
	// a gap still separates an unrelated background edge from the text.
	int const earliest_visible = std::max(0, best_start - 2);
	while (first_visible > earliest_visible && normalized[first_visible - 1] >= visible_threshold)
		--first_visible;

	result.detected = true;
	result.outer_index = first_visible;
	result.inner_index = outside_count;
	result.confidence = std::clamp(
		relative_improvement * (1.0 - std::min(noise, 1.0)),
		0.0,
		1.0);
	return result;
}

PlateauReference BuildPlateauReference(std::span<double const> platform_samples) {
	PlateauReference result;
	if (platform_samples.size() < 2)
		return result;
	double const platform_level = Median(platform_samples);
	if (platform_level <= 0.08)
		return result;

	std::vector<double> deviations;
	deviations.reserve(platform_samples.size());
	for (double sample : platform_samples)
		deviations.push_back(std::abs(sample - platform_level));
	double const robust_noise = 1.4826 * Median(deviations);
	auto const [platform_minimum, platform_maximum] = std::minmax_element(
		platform_samples.begin(),
		platform_samples.end());
	double const platform_spread = *platform_maximum - *platform_minimum;
	result.valid = true;
	result.level = platform_level;
	result.level_band = std::max(
		std::abs(platform_level) * 0.005,
		3.0 * robust_noise);
	result.spread_limit = std::max(
		std::abs(platform_level) * 0.01,
		platform_spread * 1.5);
	return result;
}

int FindConfirmedPlateauStart(
	std::span<double const> samples,
	PlateauReference const& platform,
	int confirmation_samples) {
	if (!platform.valid || confirmation_samples < 2 || static_cast<int>(samples.size()) < confirmation_samples)
		return -1;

	for (int start = 0;
		 start + confirmation_samples <= static_cast<int>(samples.size());
		 ++start) {
		auto const window = samples.subspan(start, confirmation_samples);
		auto const [minimum, maximum] = std::minmax_element(window.begin(), window.end());
		double const level = Median(window);
		if (*minimum >= platform.level - platform.level_band && level <= platform.level + platform.level_band && *maximum - *minimum <= platform.spread_limit)
			return start;
	}
	return -1;
}

int FindConfirmedPlateauStart(
	std::span<double const> samples,
	std::span<double const> platform_samples,
	int confirmation_samples) {
	if (static_cast<int>(platform_samples.size()) < confirmation_samples)
		return -1;
	return FindConfirmedPlateauStart(
		samples,
		BuildPlateauReference(platform_samples),
		confirmation_samples);
}

} // namespace aegisub::video_analysis
