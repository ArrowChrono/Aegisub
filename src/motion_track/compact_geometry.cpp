#include "compact_geometry.h"

#include "geometry_apply.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../perspective_ass_bounds.h"
#include "../perspective_ass_state.h"
#include "../perspective_tag_solver.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace aegisub::motion_track {
namespace {
// Each scalar sample constrains the same exponent between the written knots.
struct AccelerationRange {
	double lower = 0;
	double upper = std::numeric_limits<double>::infinity();

	bool Intersect(double a, double b, double value, double tolerance, double u) {
		if (a == b || u <= 0 || u >= 1) {
			return std::abs(value - (u >= 1 ? b : a)) <= tolerance;
		}
		double lo = (value - tolerance - a) / (b - a);
		double hi = (value + tolerance - a) / (b - a);
		if (lo > hi) {
			std::swap(lo, hi);
		}
		if (hi <= 0 || lo >= 1) {
			return false;
		}
		double const log_u = std::log(u);
		if (hi < 1) {
			lower = std::max(lower, std::log(hi) / log_u);
		}
		if (lo > 0) {
			upper = std::min(upper, std::log(lo) / log_u);
		}
		return lower <= upper;
	}

	[[nodiscard]] double Shortest() const {
		if (lower <= 1 && upper >= 1) {
			return 1;
		}
		double const candidate = std::isfinite(upper) ? lower + ((upper - lower) * 0.5) : lower + 1;
		for (int factor = 1; factor < 1000000; factor *= 10) {
			double const shorter = std::round(candidate * factor) / factor;
			if (shorter > 0 && shorter >= lower && shorter <= upper) {
				return shorter;
			}
		}
		return std::round(candidate * 1e6) / 1e6;
	}
};

std::optional<double> FitPoseAcceleration(std::span<PoseSample const> points,
	std::span<double const> tolerances, size_t first, size_t last) {
	auto const& a = points[first];
	auto const& b = points[last];
	AccelerationRange range;
	for (size_t i = first + 1; i < last; ++i) {
		double const u = static_cast<double>(points[i].time - a.time) / (b.time - a.time);
		for (size_t c = 0; c < tolerances.size(); ++c) {
			if (!range.Intersect(a.written[c], b.written[c], points[i].values[c], tolerances[c], u)) {
				return std::nullopt;
			}
		}
	}
	double const acceleration = range.Shortest();
	if (!std::isfinite(acceleration) || acceleration <= 0) {
		return std::nullopt;
	}
	return acceleration;
}

// The scalar fit proposes an exponent. For projective poses a change in one
// channel can cancel another, so split on the landed error instead.
std::optional<double> FitRamp(std::span<PoseSample const> points, std::span<double const> tolerances,
	PoseError const& projected_error, size_t first, size_t last, size_t& worst) {
	auto const acceleration = FitPoseAcceleration(points, tolerances, first, last);
	auto const& a = points[first];
	auto const& b = points[last];
	double worst_error = 0;
	for (size_t i = first + 1; i < last; ++i) {
		double const u = static_cast<double>(points[i].time - a.time) / (b.time - a.time);
		double const progress = acceleration ? std::pow(u, *acceleration) : u;
		PoseValues values{};
		double error = 0;
		for (size_t c = 0; c < tolerances.size(); ++c) {
			values[c] = a.written[c] + ((b.written[c] - a.written[c]) * progress);
			if (!projected_error) {
				error = std::max(error, std::abs(points[i].values[c] - values[c]) / tolerances[c]);
			}
		}
		if (projected_error) {
			error = projected_error(i, values);
		}
		if (error > worst_error) {
			worst = i;
			worst_error = error;
		}
	}
	if (worst_error <= 1) {
		return acceleration.value_or(1.0);
	}
	return std::nullopt;
}

} // namespace

std::vector<PosePiece> FitPosePieces(std::span<PoseSample const> points,
	std::span<double const> tolerances, PoseError const& projected_error) {
	if (points.empty()) {
		return {};
	}
	if (tolerances.empty() || tolerances.size() > points.front().values.size()) {
		throw std::invalid_argument("invalid Compact pose channel count");
	}
	auto fit = [&](size_t first, size_t last, size_t& worst) {
		return FitRamp(points, tolerances, projected_error, first, last, worst);
	};
	std::vector<PosePiece> fitted;
	std::vector<PosePiece> pending{{.i0 = 0, .i1 = points.size() - 1}};
	while (!pending.empty()) {
		auto piece = pending.back();
		pending.pop_back();
		size_t worst = piece.i0 + 1;
		if (auto acceleration = fit(piece.i0, piece.i1, worst)) {
			piece.acceleration = *acceleration;
			fitted.push_back(piece);
			continue;
		}
		pending.push_back({.i0 = worst, .i1 = piece.i1});
		pending.push_back({.i0 = piece.i0, .i1 = worst});
	}
	// A split chosen for the whole interval need not remain necessary after its
	// neighbours have been fitted. Prune transforms, never position boundaries.
	for (size_t i = 0; i + 1 < fitted.size();) {
		size_t worst = 0;
		if (auto acceleration = fit(fitted[i].i0, fitted[i + 1].i1, worst)) {
			fitted[i].i1 = fitted[i + 1].i1;
			fitted[i].acceleration = *acceleration;
			fitted.erase(fitted.begin() + i + 1);
			if (i > 0) {
				--i;
			}
		}
		else {
			++i;
		}
	}
	return fitted;
}

std::optional<perspective::ForwardInput> PrepareCompactGeometry(
	AssFile const& file, AssDialogue const& line, ApplyPlanInput const& input,
	double max_scale_x, std::optional<perspective::AssBoundsResult>& measured_bounds) {
	using namespace perspective;
	if (input.script_width <= 0 || input.script_height <= 0 ||
		input.storage_width <= 0 || input.storage_height <= 0 ||
		line.End.GetMillisecond() <= line.Start.GetMillisecond() ||
		!std::isfinite(max_scale_x) || max_scale_x <= 0 || max_scale_x > MaxTransformParameter)
		return std::nullopt;

	auto const frozen = StageSeedPosition(file, line, input);
	int const capture_time = std::clamp(input.seed_time_ms,
										line.Start.GetMillisecond(), line.End.GetMillisecond() - 1);
	auto const evaluated = PerspectiveEvent(file, frozen, {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)}).At(capture_time);
	// A named reset can still yield one homogeneous static geometry. We only
	// measure the source here; Perspective's rewrite restriction does not apply.
	if (!evaluated || evaluated.recovered_layout ||
		(evaluated.apply_blocker != AssApplyBlocker::None && evaluated.apply_blocker != AssApplyBlocker::UnsupportedNamedReset)) {
		return std::nullopt;
	}
	if (!evaluated.value.drawing_mode &&
		(!input.text_extents || evaluated.value.text_style.font_name.empty()))
		return std::nullopt;

	ForwardInput source;
	source.play_resolution = {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)};
	source.video_storage_resolution = Resolution{.width = static_cast<double>(input.storage_width), .height = static_cast<double>(input.storage_height)};
	int const layout_x = file.GetScriptInfoAsInt("LayoutResX");
	int const layout_y = file.GetScriptInfoAsInt("LayoutResY");
	if (layout_x > 0 && layout_y > 0)
		source.layout_resolution = Resolution{.width = static_cast<double>(layout_x), .height = static_cast<double>(layout_y)};
	auto const layout_aspect = ResolvePerspectiveLayoutAspect(source);
	if (!layout_aspect)
		return std::nullopt;

	// Scale does not change the untransformed box, but can trigger automatic
	// wrapping. Measure once against the widest source/reference/candidate
	// scale so a later zoom cannot silently invalidate the cached layout.
	measured_bounds = MeasureUnscaledAssBounds({.line = &frozen, .state = &evaluated.value, .text_extents = input.text_extents, .layout_aspect = *layout_aspect});
	if (!*measured_bounds)
		return std::nullopt;
	auto bounds_state = evaluated.value;
	bounds_state.transform.scale_x = std::max(evaluated.value.transform.scale_x, max_scale_x);
	if (CheckAssPoseBounds(measured_bounds->value, evaluated.value, bounds_state) != AssBoundsError::None)
		return std::nullopt;
	source.bounds = measured_bounds->value;
	source.state = evaluated.value.transform;
	// Multi-line text is sheared per baseline by the renderer, not as one box.
	if (source.bounds.multiline_text && (source.state.shear_x != 0.0 || source.state.shear_y != 0.0))
		return std::nullopt;
	if (!ForwardQuad(source))
		return std::nullopt;
	return source;
}

} // namespace aegisub::motion_track
