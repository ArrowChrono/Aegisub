#include "local_features.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace aegisub::video_analysis {
namespace {
constexpr int radius = 12;
constexpr int profiles = 24;

ImagePoint Along(ImagePoint p, ImagePoint direction, double distance) {
	return {.x = p.x + (direction.x * distance), .y = p.y + (direction.y * distance)};
}
ImagePoint Difference(ImagePoint a, ImagePoint b) { return {.x = a.x - b.x, .y = a.y - b.y}; }
double Cross(ImagePoint a, ImagePoint b) { return (a.x * b.y) - (a.y * b.x); }

double Gray(BgraView const& image, ImagePoint p) {
	double const x = p.x - .5;
	double const y = p.y - .5;
	int const ix = static_cast<int>(x);
	int const iy = static_cast<int>(y);
	auto row = [&](int j) {
		auto const *pixel = image.data + (static_cast<std::ptrdiff_t>(LogicalRowToPhysicalRow(j, image.height, image.flipped)) * image.stride) + (4 * ix);
		double const left = BgraPixelToGray(pixel);
		return left + ((x - ix) * (BgraPixelToGray(pixel + 4) - left));
	};
	double const top = row(iy);
	return top + ((y - iy) * (row(iy + 1) - top));
}

// One dominant transition per normal. The extra taps support the gradient
// centroid at the ends of the search band without extending the allowed fit.
std::optional<double> Peak(BgraView const& image, ImagePoint center, ImagePoint normal) {
	constexpr int extent = radius + 4;
	auto inside = [&](ImagePoint p) { return p.x >= .5 && p.y >= .5 && p.x < image.width - .5 && p.y < image.height - .5; };
	if (!inside(Along(center, normal, -extent)) || !inside(Along(center, normal, extent))) {
		return {};
	}
	std::array<double, 2 * extent> gradient;
	double previous = Gray(image, Along(center, normal, -extent));
	for (int i = 0; i < 2 * extent; ++i) {
		double const next = Gray(image, Along(center, normal, i + 1 - extent));
		gradient[i] = next - previous;
		previous = next;
	}
	int peak = extent - radius - 1;
	for (int i = peak + 1; i <= extent + radius; ++i) {
		if (std::abs(gradient[i]) > std::abs(gradient[peak])) {
			peak = i;
		}
	}
	double const strength = std::abs(gradient[peak]);
	if (strength < 18) {
		return {};
	}
	double moment = 0;
	double weight = 0;
	for (int i = extent - radius - 1; i <= extent + radius; ++i) {
		// A blurred step spreads over neighboring taps with the same polarity.
		if (std::abs(gradient[i]) >= strength * .75 && (std::abs(i - peak) > 3 || gradient[i] * gradient[peak] < 0)) {
			return {};
		}
	}
	for (int i = peak - 3; i <= peak + 3; ++i) {
		double const w = std::copysign(1., gradient[peak]) * gradient[i];
		if (w > 0) {
			moment += (i + .5 - extent) * w;
			weight += w;
		}
	}
	if (weight < 40) {
		return {};
	}
	return moment / weight;
}

struct Sample {
	double t, offset;
};
// Use widely separated profile pairs to seed a consensus, then refit the
// supporting points. t runs from zero to one along the requested segment.
std::optional<LocalEdge> Fit(std::array<Sample, profiles> const& points, int count, ImagePoint a, ImagePoint b, ImagePoint normal) {
	if (count < profiles * 2 / 3) {
		return {};
	}
	double best = 0;
	double intercept = 0;
	double slope = 0;
	for (int i = 0; i < count; ++i) {
		for (int j = i + 1; j < count; ++j) {
			double const span = points[j].t - points[i].t;
			if (span < .5) {
				continue;
			}
			double const m = (points[j].offset - points[i].offset) / span;
			double const c = points[i].offset - (m * points[i].t);
			double score = 0;
			for (int k = 0; k < count; ++k) {
				double const error = points[k].offset - c - (m * points[k].t);
				score += std::max(0., 1. - (4 * error * error));
			}
			if (score > best) {
				best = score;
				intercept = c;
				slope = m;
			}
		}
	}
	double sum = 0;
	double st = 0;
	double sy = 0;
	double stt = 0;
	double sty = 0;
	int support = 0;
	for (int i = 0; i < count; ++i) {
		auto const [t, y] = points[i];
		double const error = y - intercept - (slope * t);
		double const weight = 1. - (4 * error * error);
		if (weight <= 0) {
			continue;
		}
		++support;
		sum += weight;
		st += weight * t;
		sy += weight * y;
		stt += weight * t * t;
		sty += weight * t * y;
	}
	if (support < profiles * 2 / 3 || best < profiles * .55) {
		return {};
	}
	double const m = ((sum * sty) - (st * sy)) / ((sum * stt) - (st * st));
	double const c = (sy - (m * st)) / sum;
	if (std::abs(c) > radius || std::abs(c + m) > radius) {
		return {};
	}
	return LocalEdge{.first = Along(a, normal, c), .second = Along(b, normal, c + m), .confidence = static_cast<double>(support) / profiles};
}
} // namespace

std::optional<LocalEdge> FindLocalEdge(BgraView const& image, ImagePoint first, ImagePoint second) {
	if ((image.data == nullptr) || image.width < 2 || image.height < 2 || image.stride / 4 < image.width) {
		return {};
	}
	auto const delta = Difference(second, first);
	double const length = std::hypot(delta.x, delta.y);
	if (!std::isfinite(length) || length < 12) {
		return {};
	}
	ImagePoint const normal{.x = -delta.y / length, .y = delta.x / length};
	std::array<Sample, profiles> points;
	int count = 0;
	for (int i = 0; i < profiles; ++i) {
		double const t = (i + .5) / profiles;
		if (auto offset = Peak(image, Along(first, delta, t), normal)) {
			points[count++] = {.t = t, .offset = *offset};
		}
	}
	return Fit(points, count, first, second, normal);
}

std::optional<LocalCorner> FindLocalCorner(BgraView const& image, ImagePoint vertex, ImagePoint previous, ImagePoint next) {
	auto const a = FindLocalEdge(image, vertex, previous);
	if (!a) {
		return {};
	}
	auto const b = FindLocalEdge(image, vertex, next);
	if (!b) {
		return {};
	}
	auto const u = Difference(a->second, a->first);
	auto const v = Difference(b->second, b->first);
	double const determinant = Cross(u, v);
	if (std::abs(determinant) < .25 * std::hypot(u.x, u.y) * std::hypot(v.x, v.y)) {
		return {};
	}
	auto const point = Along(a->first, u, Cross(Difference(b->first, a->first), v) / determinant);
	if (std::abs(point.x - vertex.x) > radius || std::abs(point.y - vertex.y) > radius) {
		return {};
	}
	return LocalCorner{.point = point, .confidence = std::min(a->confidence, b->confidence)};
}
} // namespace aegisub::video_analysis
