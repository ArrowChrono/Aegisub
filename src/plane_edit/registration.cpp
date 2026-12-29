#include "registration.h"
#include "../geometry/perspective_quad_geometry.h"
#include "../video_analysis/gray_convert.h"
#include "../video_analysis/ncc.h"
#include "../video_analysis/photometric_moments.h"
#include "../video_analysis/structure_tensor.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace aegisub::plane_edit {
using namespace motion_track;
namespace {
using Matrix = std::array<double, 9>;
using perspective::Matrix3;

using video_analysis::PixelRange;
using video_analysis::PixelRows;

// Convexity makes the selected pixel centers contiguous on each scanline.
std::vector<PixelRange> Rasterize(perspective::Quad const& quad, RoiRect crop) {
	std::vector<PixelRange> rows(crop.h);
	for (int y = 0; y < crop.h; ++y) {
		auto& range = rows[y];
		for (int x = 0; x < crop.w; ++x) {
			perspective::Vec2 const center{.x = crop.x + 0.5 + x, .y = crop.y + 0.5 + y};
			bool inside = true;
			for (size_t i = 0; i < quad.size(); ++i) {
				auto const edge = quad[(i + 1) % quad.size()] - quad[i];
				if (edge.Cross(center - quad[i]) < 0) {
					inside = false;
					break;
				}
			}
			if (inside) {
				if (range.end == 0) {
					range.begin = x;
				}
				range.end = x + 1;
			}
		}
	}
	return rows;
}

// A reduced pixel is usable only when all four source pixels were selected.
std::vector<PixelRange> ReduceSupport(PixelRows rows) {
	std::vector<PixelRange> result(rows.size() / 2);
	for (size_t i = 0; i < result.size(); ++i) {
		auto const a = rows[2 * i];
		auto const b = rows[(2 * i) + 1];
		int const begin = (std::max(a.begin, b.begin) + 1) / 2;
		int const end = std::min(a.end, b.end) / 2;
		if (begin < end) {
			result[i] = {.begin = begin, .end = end};
		}
	}
	return result;
}

bool SupportsGradient(PixelRows rows, int x, int y) {
	if (rows.empty()) {
		return true;
	}
	return x > rows[y].begin && x + 1 < rows[y].end &&
		x >= rows[y - 1].begin && x < rows[y - 1].end &&
		x >= rows[y + 1].begin && x < rows[y + 1].end;
}

bool ValidView(GrayView view, int minimum = 4) {
	return view.data != nullptr && view.width >= minimum && view.height >= minimum && view.stride >= view.width;
}

bool Sample(GrayView image, double x, double y, double& value) {
	if (!(x >= 0 && y >= 0 && x < image.width - 1 && y < image.height - 1)) {
		return false;
	}
	int const ix = static_cast<int>(x);
	int const iy = static_cast<int>(y);
	double const fx = x - ix;
	double const fy = y - iy;
	auto const *top = image.data + (static_cast<std::int64_t>(iy) * image.stride) + ix;
	auto const *bottom = top + image.stride;
	value = ((1 - fy) * (((1 - fx) * top[0]) + (fx * top[1]))) + (fy * (((1 - fx) * bottom[0]) + (fx * bottom[1])));
	return true;
}

bool Solve(double a[8][8], double b[8], double x[8], int count, double min_pivot) {
	for (int col = 0; col < count; ++col) {
		int pivot = col;
		for (int row = col + 1; row < count; ++row) {
			if (std::abs(a[row][col]) > std::abs(a[pivot][col])) {
				pivot = row;
			}
		}
		if (std::abs(a[pivot][col]) < min_pivot) {
			return false;
		}
		if (pivot != col) {
			std::swap(a[pivot], a[col]);
			std::swap(b[pivot], b[col]);
		}
		for (int row = col + 1; row < count; ++row) {
			double const factor = a[row][col] / a[col][col];
			for (int k = col; k < count; ++k) {
				a[row][k] -= factor * a[col][k];
			}
			b[row] -= factor * b[col];
		}
	}
	for (int row = count; row > 0;) {
		--row;
		double value = b[row];
		for (int k = row + 1; k < count; ++k) {
			value -= a[row][k] * x[k];
		}
		x[row] = value / a[row][row];
	}
	return true;
}

double Median(std::vector<double>& values) {
	if (values.empty()) {
		return std::numeric_limits<double>::infinity();
	}
	auto middle = values.begin() + (values.size() - 1) / 2;
	std::nth_element(values.begin(), middle, values.end());
	return *middle;
}

bool Project(Matrix const& h, double x, double y, double& px, double& py) {
	double const w = (h[6] * x) + (h[7] * y) + 1;
	if (!std::isfinite(w) || w < 0.2) {
		return false;
	}
	px = ((h[0] * x) + (h[1] * y) + h[2]) / w;
	py = ((h[3] * x) + (h[4] * y) + h[5]) / w;
	return std::isfinite(px) && std::isfinite(py);
}

using Moments = video_analysis::PhotometricMoments;

} // namespace
PlanarTrackerBackend::PlanarTrackerBackend(TrackModel model, bool track_defocus) : model_(model), track_defocus_(track_defocus) {
	if (model == TrackModel::Translation) {
		config_.ncc_min = 0.55;
		config_.max_corner_step = 1;
		config_.max_occlusion_fraction = 0.5;
	}
	if (model == TrackModel::Similarity) {
		config_.ncc_min = 0.55;
		config_.max_iterations = 30;
		config_.min_area_ratio_per_step = 0.75 * 0.75;
		config_.max_area_ratio_per_step = 1.333 * 1.333;
		config_.max_occlusion_fraction = 0.5;
	}
}

PlanarTrackerBackend::PlanarTrackerBackend(TrackModel model, PlanarTrackerConfig config)
	: model_(model), config_(config) {}

TrackModel PlanarTrackerBackend::Model() const { return model_; }

std::string_view PlanarTrackerBackend::Name() const noexcept {
	if (model_ == TrackModel::Similarity) {
		return "ecc-similarity";
	}
	if (model_ == TrackModel::Translation) {
		return "ncc-pyramid";
	}
	return model_ == TrackModel::Affine ? "ecc-affine" : "ecc-homography";
}

TrackStatus PlanarTrackerBackend::Reset(TrackerSeed const& seed) {
	levels_.clear();
	blurred_.clear();
	defocus_reference_.reset();
	texture_ = SeedTexture::Unknown;
	if ((model_ != TrackModel::Translation && model_ != TrackModel::Similarity && model_ != TrackModel::Affine && model_ != TrackModel::Homography) || seed.model != model_) {
		return TrackStatus::Unsupported;
	}
	if (!ValidView(seed.template_gray, model_ == TrackModel::Translation ? 1 : 4)) {
		return TrackStatus::InvalidInput;
	}
	levels_.reserve(3);
	auto& base = levels_.emplace_back().pixels;
	auto const src = seed.template_gray;
	if (!video_analysis::CropGray(src, {.w = src.width, .h = src.height}, base)) {
		levels_.clear();
		return TrackStatus::InvalidInput;
	}
	if (seed.region) {
		if (src.width != seed.roi.w || src.height != seed.roi.h || !perspective::ValidateQuad(*seed.region)) {
			levels_.clear();
			return TrackStatus::InvalidInput;
		}
		levels_.front().rows = Rasterize(*seed.region, seed.roi);
	}
	texture_ = BuildLevels();
	if (track_defocus_ && model_ == TrackModel::Similarity && !seed.region && src.width >= 64 && src.height >= 64) {
		try {
			defocus_reference_.emplace(video_analysis::FocusPatch(src, (src.width - 64) / 2, (src.height - 64) / 2));
		}
		catch (std::invalid_argument const&) {
			// Weak or ambiguous central detail does not prevent tracking the full region.
			defocus_reference_.reset();
		}
	}
	if (seed.region && levels_.front().points.size() < 8) {
		levels_.clear();
		texture_ = SeedTexture::Unknown;
		return TrackStatus::InvalidInput;
	}
	return TrackStatus::Ok;
}

GrayView PlanarTrackerBackend::Template(int level) const noexcept {
	return std::in_range<size_t>(level) && static_cast<size_t>(level) < levels_.size() ? levels_[level].pixels.View() : GrayView{};
}

PixelRows PlanarTrackerBackend::Support(int level) const {
	return levels_.at(level).rows;
}

void PlanarTrackerBackend::RefreshTemplate(GrayView image, int x, int y, double alpha) {
	auto& base = levels_.at(0).pixels;
	if (!ValidView(image, 1) || x < 0 || y < 0 || x > image.width - base.width || y > image.height - base.height || !(alpha >= 0 && alpha <= 1)) {
		throw std::invalid_argument("Invalid tracking template refresh");
	}
	for (int row = 0; row < base.height; ++row) {
		auto const *src = image.data + (static_cast<std::int64_t>(y + row) * image.stride) + x;
		auto *dst = base.gray.data() + (static_cast<std::int64_t>(row) * base.stride);
		for (int col = 0; col < base.width; ++col) {
			dst[col] = static_cast<std::uint8_t>(((1 - alpha) * dst[col]) + (alpha * src[col]) + 0.5);
		}
	}
	blurred_.clear();
	levels_.resize(1);
	levels_.front().points.clear();
	BuildLevels();
}

SeedTexture PlanarTrackerBackend::BuildLevels() {
	auto const width = levels_.front().pixels.width;
	auto const height = levels_.front().pixels.height;
	double const radius = std::max(width, height) * 0.5;
	video_analysis::StructureTensor tensor;
	for (int scale = 1;; scale *= 2) {
		auto& level = levels_.back();
		auto const image = level.pixels.View();
		int const stride = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(image.width) * image.height / std::max(64, config_.max_samples)))));
		// Bin the sampled lattice so large templates do not allocate empty blocks.
		int const block_side = 8 * stride;
		int const columns = 1 + ((image.width - 3) / block_side);
		level.blocks = static_cast<size_t>(columns) * (1 + ((image.height - 3) / block_side));
		for (int y = 1; y < image.height - 1; y += stride) {
			for (int x = 1; x < image.width - 1; x += stride) {
				if (!SupportsGradient(level.rows, x, y)) {
					continue;
				}
				auto const *p = image.data + (static_cast<std::int64_t>(y) * image.stride) + x;
				double const gx = (p[1] - p[-1]) * 0.5 * radius / scale;
				double const gy = (p[image.stride] - p[-image.stride]) * 0.5 * radius / scale;
				if (scale == 1) {
					tensor.Add(gx, gy);
				}
				// Keep every level in seed-centered coordinates, even for odd patch dimensions.
				double const u = (((x + 0.5) * scale) - (width * 0.5)) / radius;
				double const v = (((y + 0.5) * scale) - (height * 0.5)) / radius;
				double const radial = (gx * u) + (gy * v);
				std::array<double, 8> const gradient = (model_ == TrackModel::Similarity || model_ == TrackModel::Translation)
					? std::array<double, 8>{gx, gy, radial, (gy * u) - (gx * v)}
					: std::array<double, 8>{gx * u, gx * v, gx, gy * u, gy * v, gy, -radial * u, -radial * v};
				level.points.push_back({.x = u, .y = v, .value = static_cast<double>(*p), .block = (static_cast<size_t>((y - 1) / block_side) * columns) + ((x - 1) / block_side), .gradient = gradient});
			}
		}
		if (scale > 1 && !level.rows.empty() && level.points.size() < 8) {
			levels_.pop_back();
			break;
		}
		if (scale == 4 || std::min(image.width, image.height) < 20) {
			break;
		}
		auto rows = ReduceSupport(level.rows);
		auto& next = levels_.emplace_back();
		next.rows = std::move(rows);
		if (!video_analysis::DownsampleGray(image, next.pixels)) {
			levels_.pop_back();
			break;
		}
	}
	texture_balance_ = tensor.EigenvalueRatio();
	// Undo the warp normalization. Below two gray levels per pixel RMS,
	// small fluctuations can look isotropic even on a featureless patch.
	if (tensor.MeanSquaredGradient() < 4 * radius * radius) {
		return SeedTexture::Weak;
	}
	return texture_balance_ < 0.03 ? SeedTexture::SingleDirection : SeedTexture::Sufficient;
}

// A sharp template's gradients and residuals both concentrate on edges. As
// focus changes, robust trimming can discard exactly the observations that
// constrain dilation and rotation. Compare the same samples at several widths
// before trimming. A separable binomial filter keeps their coordinates fixed.
void PlanarTrackerBackend::BuildBlurredTemplates() {
	auto const& full = levels_.front();
	auto const image = full.pixels.View();
	int const w = image.width, h = image.height;
	double const radius = std::max(w, h) * .5;
	std::vector<float> values(full.pixels.gray.begin(), full.pixels.gray.end());
	std::vector<float> temp(values.size());
	// Keep fine steps near sharp focus. Wider spacing here biases the
	// scale of narrow strokes, while large widths need fewer samples.
	for (int step : {1, 1, 1, 2, 2, 3, 4, 6, 8}) {
		for (int y = 0; y < h; ++y) {
			auto const offset = static_cast<size_t>(y) * image.stride;
			for (int x = 0; x < w; ++x)
				temp[offset + x] = .25f * (values[offset + std::max(0, x - step)] + 2 * values[offset + x] + values[offset + std::min(w - 1, x + step)]);
		}
		for (int y = 0; y < h; ++y) {
			auto const offset = static_cast<size_t>(y) * image.stride;
			auto const top = static_cast<size_t>(std::max(0, y - step)) * image.stride;
			auto const bottom = static_cast<size_t>(std::min(h - 1, y + step)) * image.stride;
			for (int x = 0; x < w; ++x)
				values[offset + x] = .25f * (temp[top + x] + 2 * temp[offset + x] + temp[bottom + x]);
		}
		auto& level = blurred_.emplace_back();
		level.points = full.points;
		for (auto& p : level.points) {
			auto const x = static_cast<int>(p.x * radius + w * .5);
			auto const y = static_cast<int>(p.y * radius + h * .5);
			auto const i = static_cast<size_t>(y) * image.stride + x;
			double const gx = (values[i + 1] - values[i - 1]) * .5 * radius;
			double const gy = (values[i + image.stride] - values[i - image.stride]) * .5 * radius;
			p.value = values[i];
			p.gradient = {gx, gy, gx * p.x + gy * p.y, gy * p.x - gx * p.y};
		}
	}
}

// Scratch is local to a step. The template levels are immutable across frames.
struct PlanarTrackerBackend::Fit {
	PlanarTrackerConfig const& config;
	TrackModel model;
	int width, height;
	double radius, cx, cy;
	Matrix search_shape;
	double best_gain = 1, best_bias = 0;
	TrackFailureReason Validate(Level const& reference, GrayView image, Matrix const& h, Matrix const& confirmed, TrackStepResult& result);
	Level const* MatchAppearance(Level const& full, std::vector<Level> const& blurred, GrayView image, Matrix& best, Matrix trial, double& score);
	bool FitEdges(Level const& reference, GrayView image, Matrix& h, Matrix trial, double& best_loss);
	TrackFailureReason Align(std::vector<Level> const& levels, GrayView input, Matrix& h);
	TrackFailureReason Refine(Level const& reference, GrayView image, Matrix& h, int scale, bool search);

	struct Observation {
		double value = 0, weight = 0, residual = 0;
	};
	std::vector<Observation> observations;
	std::vector<double> absolute;
	std::vector<double> scores;
	std::vector<int> counts;
	std::vector<bool> kept;
	std::vector<size_t> populated;

	double median = 0;
	double gain = 1;
	double error = 0;
	double bias = 0;

	Moments Observe(Level const& reference, GrayView image, Matrix const& h, double factor) {
		auto const& points = reference.points;
		observations.resize(points.size());
		Moments fit;
		for (size_t i = 0; i < points.size(); ++i) {
			auto const& p = points[i];
			auto& obs = observations[i];
			double px = 0;
			double py = 0;
			bool const valid = Project(h, p.x, p.y, px, py) && Sample(image, ((cx + (radius * px) + 0.5) * factor) - 0.5, ((cy + (radius * py) + 0.5) * factor) - 0.5, obs.value);
			obs.weight = valid ? 1 : 0;
			if (valid) {
				fit.Add(p.value, obs.value);
			}
		}

		return fit;
	}

	// Offscreen blocks must not influence the median or rejection budget.
	bool SelectVisibleBlocks(double max_occlusion) {
		populated.clear();
		for (size_t b = 0; b < counts.size(); ++b) {
			if (counts[b] > 0) {
				scores[populated.size()] = scores[b] / counts[b];
				populated.push_back(b);
			}
		}
		scores.resize(populated.size());
		if (!video_analysis::SelectInlierBlocks(scores, {.max_reject_fraction = max_occlusion}, kept)) {
			return false;
		}
		kept.resize(counts.size());
		// Expand backwards so a gap cannot overwrite a later selection.
		for (size_t i = populated.size(); i > 0; --i) {
			kept[populated[i - 1]] = kept[i - 1];
		}
		return true;
	}

	// Reject moving background before fitting illumination. A global gain fitted to
	// occluded pixels can raise the residual of an otherwise stationary plane.
	Moments Reweight(Level const& reference, Moments fit, bool trim_blocks, double max_occlusion) {
		auto const& points = reference.points;
		auto const blocks = reference.blocks;
		double const variance = fit.ReferenceEnergy();
		if (variance < fit.count * fit.count || fit.count == 0) {
			return {};
		}
		gain = std::clamp(fit.Gain(), 0.25, 4.0);
		bias = (fit.v - (gain * fit.t)) / fit.count;
		absolute.clear();
		for (size_t i = 0; i < points.size(); ++i) {
			auto const& obs = observations[i];
			if (obs.weight > 0) {
				double const raw = std::abs(obs.value - points[i].value);
				double const corrected = std::abs(obs.value - ((gain * points[i].value) + bias));
				absolute.push_back(raw - corrected);
			}
		}
		if (Median(absolute) < 0) {
			gain = 1;
			bias = 0;
		}
		absolute.clear();
		if (trim_blocks) {
			scores.assign(blocks, 0);
			counts.assign(blocks, 0);
		}
		for (size_t i = 0; i < points.size(); ++i) {
			auto& obs = observations[i];
			if (obs.weight > 0) {
				obs.residual = obs.value - ((gain * points[i].value) + bias);
				absolute.push_back(std::abs(obs.residual));
				if (trim_blocks) {
					scores[points[i].block] += std::abs(obs.residual);
					++counts[points[i].block];
				}
			}
		}
		bool const trim = trim_blocks && SelectVisibleBlocks(max_occlusion);
		median = Median(absolute);
		double const cutoff = std::max(6.0, 4.685 * 1.4826 * median);
		fit = {};
		for (size_t i = 0; i < points.size(); ++i) {
			auto& obs = observations[i];
			if (obs.weight == 0) {
				continue;
			}
			if (trim && !kept[points[i].block]) {
				obs.weight = 0;
				continue;
			}
			double const r = obs.residual / cutoff;
			obs.weight = std::abs(r) < 1 ? (1 - (r * r)) * (1 - (r * r)) : 0;
			fit.Add(points[i].value, obs.value, obs.weight);
		}

		return fit;
	}

	static bool HasGradient(Point const& point) {
		return point.gradient[0] != 0 || point.gradient[1] != 0;
	}

	TrackFailureReason ValidateAppearance(Level const& full, TrackStepResult& result) {
		// Block rejection protects the estimate, but publication must be scored
		// on all visible samples, including those excluded during refinement.

		absolute.clear();
		for (size_t i = 0; i < full.points.size(); ++i) {
			auto& obs = observations[i];
			if (obs.weight > 0) {
				obs.residual = std::abs(obs.value - ((best_gain * full.points[i].value) + best_bias));
				absolute.push_back(obs.residual);
			}
		}
		result.residual = Median(absolute);
		double const cutoff = std::max(6.0, 3 * 1.4826 * result.residual);
		Moments inliers;
		size_t edges = 0;
		size_t matched_edges = 0;
		for (size_t i = 0; i < full.points.size(); ++i) {
			auto const& obs = observations[i];
			bool const inlier = obs.weight > 0 && obs.residual <= cutoff;
			if (inlier) {
				inliers.Add(full.points[i].value, obs.value);
			}
			if (model == TrackModel::Similarity && HasGradient(full.points[i])) {
				++edges;
				matched_edges += static_cast<size_t>(inlier);
			}
		}
		// A flat majority can meet the area budget and leave a high NCC on
		// unrelated fragments. Apply the same budget to sparse edges even
		// when a change in appearance made the median residual nonzero.
		double const min_fraction = 1 - config.max_occlusion_fraction;
		bool const lost_edges = edges * 2 < full.points.size() && matched_edges < min_fraction * edges;
		result.inlier_fraction = inliers.count / static_cast<double>(full.points.size());
		double const ncc = inliers.Correlation();
		if (lost_edges || result.inlier_fraction < min_fraction || ncc < config.ncc_min) {
			return TrackFailureReason::NccLow;
		}
		if (result.residual > config.residual_max) {
			return TrackFailureReason::ResidualHigh;
		}
		result.confidence = std::clamp(ncc, 0.0, 1.0);
		return TrackFailureReason::None;
	}

	// A flat background can give a high inlier NCC even after all useful
	// edges disappear. Require support on the edges themselves and a stable
	// pivot for each normalized motion parameter, including rotation.
	bool SupportsSparsePose(Level const& reference, GrayView image, Matrix const& h) {
		auto const fit = Reweight(reference, Observe(reference, image, h, 1), true, config.max_occlusion_fraction);
		if (fit.Correlation() < config.ncc_min) {
			return false;
		}
		double energy = 0;
		double edges = 0;
		double matched = 0;
		for (size_t i = 0; i < reference.points.size(); ++i) {
			if (!HasGradient(reference.points[i])) {
				continue;
			}
			auto const& g = reference.points[i].gradient;
			energy += (g[0] * g[0]) + (g[1] * g[1]);
			++edges;
			matched += observations[i].weight;
		}
		// Translation and shape use the same radius normalization. Compare
		// pivots to the original gradient energy so a nearly circular remnant
		// cannot pass on the small rotation signal from pixel quantization.
		constexpr double min_pivot_fraction = .03;
		double delta[8] = {};
		return edges > 0 && matched >= (1 - config.max_occlusion_fraction) * edges &&
			SolveUpdate(reference, fit.count, delta, min_pivot_fraction * energy);
	}

	bool SolveUpdate(Level const& reference, double weight, double (&delta)[8], double min_pivot = 1e-10) {
		auto const& points = reference.points;
		int parameter_count = 8;
		if (model == TrackModel::Translation) {
			parameter_count = 2;
		}
		else if (model == TrackModel::Similarity) {
			parameter_count = 4;
		}
		else if (model == TrackModel::Affine) {
			parameter_count = 6;
		}
		double normal[8][8] = {};
		double rhs[8] = {};
		error = 0;

		for (size_t i = 0; i < points.size(); ++i) {
			auto const& obs = observations[i];
			if (obs.weight == 0) {
				continue;
			}
			auto const& p = points[i];
			error += obs.weight * obs.residual * obs.residual;
			for (int row = 0; row < parameter_count; ++row) {
				double const g = obs.weight * p.gradient[row];
				rhs[row] += g * obs.residual / gain;
				for (int col = 0; col <= row; ++col) {
					normal[row][col] += g * p.gradient[col];
				}
			}
		}
		error /= weight;
		for (int row = 0; row < parameter_count; ++row) {
			for (int col = 0; col < row; ++col) {
				normal[col][row] = normal[row][col];
			}
		}

		if (!Solve(normal, rhs, delta, parameter_count, min_pivot)) {
			return false;
		}
		if (model == TrackModel::Translation) {
			delta[2] = delta[0];
			delta[5] = delta[1];
			delta[0] = delta[1] = 0;
		}
		else if (model == TrackModel::Similarity) {
			// Expand translation, uniform dilation and rotation into the common warp.
			auto const [tx, ty, dilation, rotation] = std::array{delta[0], delta[1], delta[2], delta[3]};
			delta[0] = delta[4] = dilation;
			delta[1] = -rotation;
			delta[2] = tx;
			delta[3] = rotation;
			delta[5] = ty;
		}
		return true;
	}
};

namespace {
bool ComposeInverse(Matrix& h, double (&delta)[8], double radius) {
	double largest = 0;
	for (double const value : delta) {
		largest = std::max(largest, std::abs(value));
	}
	if (largest * radius < 0.001) {
		return false;
	}
	if (largest > 0.15) {
		for (auto& v : delta) {
			v *= 0.15 / largest;
		}
	}
	// Inverse compositional update in normalized seed coordinates.
	auto const inverse = Matrix3({1 + delta[0], delta[1], delta[2], delta[3], 1 + delta[4], delta[5], delta[6], delta[7], 1}).Inverse();
	if (!inverse) {
		return false;
	}
	auto next = (Matrix3(h) * *inverse).Values();
	if (!std::isfinite(next[8]) || next[8] < 1e-6) {
		return false;
	}
	double const divisor = next[8];
	for (auto& v : next) {
		v /= divisor;
	}
	if (Matrix3(next).Determinant() <= 1e-6) {
		return false;
	}

	h = next;
	return true;
}

bool SeedTranslation(Matrix& h, GrayView templ, PixelRows rows, GrayView image, int scale, int width, int height,
					 double cx, double cy, double radius, double reach_pixels, double prior) {
	// Only seed from peaks above the noise floor. Final acceptance always uses the full resolution.

	double const left = (cx + 0.5 - (width * 0.5)) / scale;
	double const upper = (cy + 0.5 - (height * 0.5)) / scale;
	int const ax = static_cast<int>(std::round(left));
	int const ay = static_cast<int>(std::round(upper));
	int const reach = static_cast<int>(std::ceil(reach_pixels / scale));

	auto const peak = video_analysis::FindBestNcc(templ, image, std::max(0, ax - reach), std::max(0, ay - reach),
												  std::min(image.width - templ.width, ax + reach), std::min(image.height - templ.height, ay + reach), {.enabled = true, .center_x = ax, .center_y = ay}, rows);
	double count = static_cast<double>(templ.width) * templ.height;
	if (!rows.empty()) {
		count = 0;
		for (auto const row : rows) {
			count += row.end - row.begin;
		}
	}
	if (peak.found && peak.ncc > std::max(prior, 4.0 / std::sqrt(count))) {
		h[2] = (peak.offset_x - left) * scale / radius;
		h[5] = (peak.offset_y - upper) * scale / radius;
		h[0] += h[2] * h[6];
		h[1] += h[2] * h[7];
		h[3] += h[5] * h[6];
		h[4] += h[5] * h[7];
		return true;
	}
	return false;
}

bool WithinCornerStep(Matrix const& h, Matrix const& initial, double radius, int width, int height, double limit) {
	for (double y : {-0.5 * height / radius, 0.5 * height / radius}) {
		for (double x : {-0.5 * width / radius, 0.5 * width / radius}) {
			double px = 0;
			double py = 0;
			double ix = 0;
			double iy = 0;
			if (!Project(h, x, y, px, py) || !Project(initial, x, y, ix, iy) ||
				radius * std::hypot(px - ix, py - iy) > limit) {
				return false;
			}
		}
	}

	return true;
}
} // namespace

TrackFailureReason PlanarTrackerBackend::Fit::Refine(Level const& reference, GrayView image, Matrix& h, int scale, bool search) {
	auto const count = static_cast<double>(reference.points.size());
	Matrix best = h;
	double best_error = std::numeric_limits<double>::infinity();
	auto failure = TrackFailureReason::NccLow;
	for (int iteration = 0; iteration <= config.max_iterations; ++iteration) {
		auto fit = Observe(reference, image, h, 1.0 / scale);
		if (fit.count < 0.75 * count) {
			failure = TrackFailureReason::Offscreen;
			break;
		}
		fit = Reweight(reference, fit, true, config.max_occlusion_fraction);
		fit = Reweight(reference, fit, false, config.max_occlusion_fraction);
		if (search && iteration == 0 && fit.Correlation() < config.ncc_min &&
			SeedTranslation(h, reference.pixels.View(), reference.rows, image, scale, width, height, cx, cy, radius, config.max_corner_step, fit.Correlation())) {
			continue;
		}
		double delta[8] = {};
		if (fit.count < 0.25 * count || !SolveUpdate(reference, fit.count, delta) || error >= best_error) {
			break;
		}
		best = h;
		best_error = error;
		best_gain = gain;
		best_bias = bias;
		failure = TrackFailureReason::None;
		if (!ComposeInverse(h, delta, radius)) {
			break;
		}
	}
	h = best;
	return failure;
}

// With a flat majority, the moving edges can be the only nonzero residuals.
// Fit the full warp before trimming. Compare local and coarse proposals on
// the same template support, charging missing samples the maximum Tukey loss.
bool PlanarTrackerBackend::Fit::FitEdges(Level const& reference, GrayView image, Matrix& h, Matrix trial, double& best_loss) {
	double best_error = std::numeric_limits<double>::infinity();
	bool accepted = false;
	gain = 1;
	for (int iteration = 0; iteration <= config.max_iterations; ++iteration) {
		auto const fit = Observe(reference, image, trial, 1);
		if (fit.count < 0.75 * static_cast<double>(observations.size())) {
			break;
		}
		double loss = 0;
		double edge_error = 0;
		for (size_t i = 0; i < observations.size(); ++i) {
			auto& obs = observations[i];
			obs.residual = obs.value - reference.points[i].value;
			auto const& g = reference.points[i].gradient;
			edge_error += obs.weight * std::abs(obs.residual) * (std::abs(g[0]) + std::abs(g[1]));
			double const r = obs.residual / 6;
			double const t = obs.weight > 0 ? std::max(0.0, 1 - (r * r)) : 0;
			loss += 1 - (t * t * t);
		}
		// A distractor outside the target cannot invalidate unchanged edges.
		if (trial == h && edge_error == 0) {
			return true;
		}
		double delta[8] = {};
		if (!SolveUpdate(reference, fit.count, delta) || error >= best_error) {
			break;
		}
		best_error = error;
		// A new pose needs untrimmed support before outliers are discarded.
		if (loss < best_loss) {
			best_loss = loss;
			accepted = error <= config.residual_max * config.residual_max;
			if (accepted) {
				h = trial;
			}
		}
		if (!ComposeInverse(trial, delta, radius)) {
			break;
		}
	}
	return accepted;
}

// Alternate pose and focus on all visible samples. A positive gain and a
// strong full-patch correlation are required to replace the robust solution.
PlanarTrackerBackend::Level const* PlanarTrackerBackend::Fit::MatchAppearance(Level const& full,
	std::vector<Level> const& blurred, GrayView image, Matrix& best, Matrix trial, double& score) {
	Level const* match = nullptr;
	double previous = 0;
	for (int iteration = 0; iteration < config.max_iterations; ++iteration) {
		auto fit = Observe(full, image, trial, 1);
		if (fit.count < .75 * observations.size() || fit.TargetEnergy() < 4 * fit.count * fit.count) break;
		auto const* selected = &full;
		for (auto const& level : blurred) {
			Moments candidate;
			for (size_t i = 0; i < observations.size(); ++i) {
				auto const& obs = observations[i];
				if (obs.weight > 0) candidate.Add(level.points[i].value, obs.value);
			}
			if (candidate.Correlation() > fit.Correlation()) {
				selected = &level;
				fit = candidate;
			}
		}
		double const correlation = fit.Correlation();
		if (correlation <= previous || fit.ReferenceEnergy() < 4 * fit.count * fit.count) break;
		previous = correlation;
		gain = fit.Gain();
		if (gain < .25 || gain > 4) break;
		bias = (fit.v - gain * fit.t) / fit.count;
		for (size_t i = 0; i < observations.size(); ++i)
			observations[i].residual = observations[i].value - (gain * selected->points[i].value + bias);
		double delta[8] = {};
		if (!SolveUpdate(*selected, fit.count, delta)) break;
		if (correlation > score && error <= config.residual_max * config.residual_max) {
			best = trial;
			score = correlation;
			best_gain = gain;
			best_bias = bias;
			match = selected;
		}
		if (!ComposeInverse(trial, delta, radius)) break;
	}
	return match;
}

TrackFailureReason PlanarTrackerBackend::Fit::Align(std::vector<Level> const& levels, GrayView input, Matrix& h) {
	// Keep a well-correlated prediction on its native grid. Coarse cells can
	// otherwise mix background motion into a thin edge.
	auto const& full = levels.front();
	auto prior_fit = Observe(full, input, h, 1);
	double const raw_correlation = prior_fit.Correlation();
	prior_fit = Reweight(full, prior_fit, true, config.max_occlusion_fraction);
	bool const sparse = model == TrackModel::Similarity && median == 0 && raw_correlation < 1 - 1e-9 &&
		2 * std::ranges::count_if(full.points, HasGradient) < std::ssize(full.points);
	double best_loss = std::numeric_limits<double>::infinity();
	// Only the local prior can use the robust edge support. A new search
	// peak must still pass the untrimmed FitEdges check.
	bool const close = sparse ? FitEdges(full, input, h, h, best_loss) || SupportsSparsePose(full, input, h)
		: prior_fit.Correlation() >= config.ncc_min && median <= config.residual_max;
	std::array<GrayPatch, 2> reduced;
	GrayView image = input;
	int top = 0;
	while (!close && top + 1 < static_cast<int>(levels.size()) && video_analysis::DownsampleGray(image, reduced[top])) {
		image = reduced[top].View();
		++top;
	}
	if (cx < 0 || cy < 0 || cx >= input.width || cy >= input.height) {
		return TrackFailureReason::Offscreen;
	}
	if (sparse && !close) {
		Matrix trial = h;
		if (!SeedTranslation(trial, levels[top].pixels.View(), levels[top].rows, image, 1 << top, width, height, cx, cy, radius, config.max_corner_step, raw_correlation) ||
			!FitEdges(full, input, h, trial, best_loss)) {
			return TrackFailureReason::NccLow;
		}
		top = 0;
	}
	for (int level = top; level >= 0; --level) {
		image = level == 0 ? input : reduced[level - 1].View();
		auto const reason = Refine(levels[level], image, h, 1 << level, !sparse && !close && level == top);
		if (level == 0 && reason != TrackFailureReason::None) {
			return reason;
		}
	}
	return TrackFailureReason::None;
}

TrackFailureReason PlanarTrackerBackend::SolveCandidate(Fit& work, TrackStepRequest const& request, Matrix& h, Level const*& reference) {
	auto const image = request.image;
	if (model_ == TrackModel::Translation) {
		return work.Refine(*reference, image, h, 1, false);
	}
	if (model_ != TrackModel::Similarity) {
		return work.Align(levels_, image, h);
	}

	Matrix const confirmed = h;
	double const cx = work.cx;
	double const cy = work.cy;
	if (request.prediction) {
		auto const& p = *request.prediction;
		work.cx = p.center_x - request.image_origin_x;
		work.cy = p.center_y - request.image_origin_y;
		h = {p.a, -p.b, 0, p.b, p.a, 0, 0, 0, 1};
	}
	work.search_shape = h;
	auto reason = work.Align(levels_, image, h);
	double sharp = work.Observe(*reference, image, h, 1).Correlation();
	if (request.prediction) {
		// Compare the refined prediction against the last pose on untrimmed
		// samples. A repeated cell can correlate perfectly after trimming.
		auto stationary = confirmed;
		stationary[2] = (cx - work.cx) / work.radius;
		stationary[5] = (cy - work.cy) / work.radius;
		auto const still = work.Observe(*reference, image, stationary, 1);
		if (still.count >= .75 * reference->points.size() && (reason != TrackFailureReason::None ||
			std::hypot(h[2], h[5]) * work.radius > config_.max_corner_step || still.Correlation() > sharp)) {
			work.cx = cx;
			work.cy = cy;
			h = work.search_shape = confirmed;
			reason = work.Align(levels_, image, h);
			sharp = work.Observe(*reference, image, h, 1).Correlation();
		}
	}
	if (!reference->rows.empty() || std::min(work.width, work.height) < 16 || sharp >= .999) {
		return reason;
	}
	if (blurred_.empty()) {
		BuildBlurredTemplates();
	}
	double score = std::max(.9, sharp + (.1 * (1 - sharp)));
	auto const* match = work.MatchAppearance(*reference, blurred_, image, h, h, score);
	if (h != work.search_shape && score < .995) {
		if (auto const* prior = work.MatchAppearance(*reference, blurred_, image, h, work.search_shape, score)) {
			match = prior;
		}
	}
	if (match == nullptr) {
		return reason;
	}
	reference = match;
	return TrackFailureReason::None;
}

TrackFailureReason PlanarTrackerBackend::Fit::Validate(Level const& reference, GrayView image, Matrix const& h,
	Matrix const& confirmed, TrackStepResult& result) {
	// A correction is relative to the entire search pose. Mixing its center
	// with the last measured shape double-counts motion during a pan and zoom.
	double const area_ratio = Matrix3(h).Determinant() / Matrix3(confirmed).Determinant();
	if (area_ratio < config.min_area_ratio_per_step || area_ratio > config.max_area_ratio_per_step ||
		!WithinCornerStep(h, search_shape, radius, width, height, config.max_corner_step)) {
		return TrackFailureReason::JumpTooLarge;
	}
	if (model == TrackModel::Similarity) {
		// All four centered corners have the same displacement under sR.
		double const corner_step = .5 * std::hypot(width, height) * std::hypot(h[0] - confirmed[0], h[3] - confirmed[3]);
		double const angle = std::atan2((h[3] * confirmed[0]) - (h[0] * confirmed[3]), (h[0] * confirmed[0]) + (h[3] * confirmed[3]));
		if (corner_step > config.max_corner_step || std::abs(angle) > config.max_rotation_per_step) {
			return TrackFailureReason::JumpTooLarge;
		}
	}
	Observe(reference, image, h, 1);
	return ValidateAppearance(reference, result);
}

TrackStepResult PlanarTrackerBackend::Step(TrackStepRequest const& request) {
	TrackStepResult result;
	result.frame = request.frame;
	auto const& hint = request.prediction;
	if (levels_.empty() || !ValidView(request.image) ||
		!std::isfinite(request.search_center_x) || !std::isfinite(request.search_center_y) ||
		(hint && (!std::isfinite(hint->center_x) || !std::isfinite(hint->center_y) || !std::isfinite(hint->a) || !std::isfinite(hint->b)))) {
		result.status = TrackStatus::InvalidInput;
		return result;
	}
	result.texture_balance = texture_balance_;
	result.inlier_fraction = 0;
	auto fail = [&](TrackFailureReason reason) {
		result.status = TrackStatus::Failed;
		result.failure = reason;
		return result;
	};
	int const width = levels_.front().pixels.width;
	int const height = levels_.front().pixels.height;
	double const radius = std::max(width, height) * 0.5;
	double const cx = request.search_center_x - request.image_origin_x;
	double const cy = request.search_center_y - request.image_origin_y;
	Matrix h = model_ == TrackModel::Translation ? TrackTransform{}.matrix : request.init_transform.matrix;
	if (!std::ranges::all_of(h, [](double v) { return std::isfinite(v); }) ||
		std::abs(h[8] - 1) > 1e-6) {
		return fail(TrackFailureReason::JumpTooLarge);
	}
	h[2] = h[5] = 0;
	h[6] *= radius;
	h[7] *= radius;
	if (model_ == TrackModel::Similarity) {
		h = {h[0], -h[3], 0, h[3], h[0], 0, 0, 0, 1};
	}
	if (model_ == TrackModel::Affine) {
		h[6] = h[7] = 0;
	}
	Matrix const confirmed = h;
	if (Matrix3(h).Determinant() <= 1e-6) {
		return fail(TrackFailureReason::JumpTooLarge);
	}

	Fit work{.config = config_, .model = model_, .width = width, .height = height, .radius = radius, .cx = cx, .cy = cy, .search_shape = confirmed};
	auto const* reference = &levels_.front();
	auto reason = SolveCandidate(work, request, h, reference);
	if (reason == TrackFailureReason::None) {
		reason = work.Validate(*reference, request.image, h, confirmed, result);
	}
	if (reason != TrackFailureReason::None) {
		return fail(reason);
	}
	double const center_x = work.cx + (radius * h[2]);
	double const center_y = work.cy + (radius * h[5]);
	if (defocus_reference_) {
		// For odd ROI sizes the central patch is half a pixel off center.
		double const u = -.5 * (width % 2), v = -.5 * (height % 2);
		auto const focus = defocus_reference_->MeasureSimilarity(request.image,
			center_x + (h[0] * u) + (h[1] * v), center_y + (h[3] * u) + (h[4] * v), h[0], h[3]);
		if (focus.failure == video_analysis::Failure::None && std::hypot(focus.dx, focus.dy) < 2)
			result.defocus = focus.width;
	}
	result.status = TrackStatus::Ok;
	result.candidate_center_x = request.image_origin_x + center_x;
	result.candidate_center_y = request.image_origin_y + center_y;
	// Remove the tracked center from the numerator before publishing the
	// shape. This also removes translation * perspective from its 2x2 part.
	result.transform.matrix = {h[0] - (h[2] * h[6]), h[1] - (h[2] * h[7]), 0,
							   h[3] - (h[5] * h[6]), h[4] - (h[5] * h[7]), 0, h[6] / radius, h[7] / radius, 1};
	return result;
}

} // namespace aegisub::plane_edit
