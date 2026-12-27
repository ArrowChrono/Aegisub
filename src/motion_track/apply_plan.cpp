#include "apply_plan.h"
#include "compact_geometry.h"
#include "geometry_apply.h"
#include "../video_analysis/auto_blur.h"

#include "../ass_time_projection.h"
#include "ass/structured_edit.h"
#include "ass/geometry_edit.h"
#include "../perspective_ass_state.h"

#include "ass/workspace.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"

#include <libaegisub/ass/time.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace aegisub::motion_track {

TrackTransform SimilarityChannels::Select(TrackTransform pose) const {
	if (scale && rotation) return pose;
	auto& m = pose.matrix;
	double const zoom = std::hypot(m[0], m[3]);
	if (!rotation) {
		m[0] = m[4] = scale ? zoom : 1;
		m[1] = m[3] = 0;
	}
	else if (zoom > 0) {
		m[0] = m[4] = m[0] / zoom;
		m[3] /= zoom;
		m[1] = -m[3];
	}
	return pose;
}

PlannedLine::PlannedLine(AssDialogue& line) : source(&line), source_id(line.Id) {}

std::vector<TrackSample const *> ResolveCoverage(std::vector<TrackSample> const& samples,
	FrameInterval anchors, FrameInterval domain, bool hold_missing) {
	if (domain.last < domain.first) return {};
	std::vector<TrackSample const *> coverage(static_cast<size_t>(domain.last - domain.first) + 1);
	// A hold can borrow a pose outside the subtitle's time range, within the tracking arm.
	auto const usable = [&](TrackSample const& sample) {
		return sample.frame >= anchors.first && sample.frame <= anchors.last && sample.status == TrackStatus::Ok;
	};
	auto const first = std::ranges::find_if(samples, usable);
	if (first == samples.end()) return coverage;
	auto const last = std::ranges::find_if(samples | std::views::reverse, usable);
	auto it = samples.begin();
	TrackSample const *previous = nullptr;
	for (size_t i = 0; i < coverage.size(); ++i) {
		int const frame = domain.first + static_cast<int>(i);
		if (frame < anchors.first || frame > anchors.last) continue;
		while (it != samples.end() && it->frame < frame) {
			if (usable(*it)) previous = &*it;
			++it;
		}
		auto const status = it != samples.end() && it->frame == frame ? it->status : TrackStatus::Missing;
		if (status == TrackStatus::Ok) coverage[i] = &*it;
		else if (hold_missing && (status == TrackStatus::Missing || status == TrackStatus::Failed))
			coverage[i] = previous ? previous : &*first;
		else if (status == TrackStatus::Failed && previous && frame < last->frame)
			coverage[i] = previous;
	}
	return coverage;
}

namespace {

struct SimilarityBase {
	double angle = 0, scale_x = 100, scale_y = 100;
	double border_x = 0, border_y = 0;
	double shadow_x = 0, shadow_y = 0;
	double blur = 0;
};

bool WithinGeometryRange(double value) {
	return std::abs(value) <= perspective::MaxAbsCoordinate;
}

// A padded reset stays verbatim in the output. Its style name must still be literal.
bool IsPaddedReset(ass::SyntaxTree const& tree, ass::Operation const& op) {
	auto const& tag = tree.Tags()[op.node];
	return op.binding == ass::Binding::Compatible && !tag.parent && tree.Slice(tag.name) == "r" &&
		tag.name.start > tag.span.start + 1 && tag.argument == op.argument &&
		tree.Slice(tag.argument).find_first_of("()") == std::string_view::npos;
}

// The same bundle must work for every run on both targets, including
// aliases resolved against different style definitions.
std::optional<ass::GeometryIssue> ResolveSimilarityBase(AssDialogue const& line, ass::Snapshot const& tree,
	ass::Fields mask, ass::EventCapture& definitions, SimilarityBase& base, ass::Fields& written) {
	using namespace ass::field;
	std::optional<ass::Run> reference;
	for (auto target : {ass::Target::Libass, ass::Target::VSFilter}) {
		auto const event = definitions.Capture(line, tree, target);
		if (ass::HasUnmodeledMarkup(target, *tree) || event.event_style < 0 ||
			std::ranges::any_of(event.resets, [](auto const& entry) { return entry.second < 0; }))
			return ass::GeometryIssue{.target = target, .fields = mask, .span = {.length = tree->Source().size()}, .reason = "unresolved style or markup"};
		auto evaluation = event.At({}, ass::EvaluateMode::ValuesOnly);
		for (auto const& op : evaluation.operations) {
			if ((op.writes & mask) != 0 && op.binding != ass::Binding::Exact && !IsPaddedReset(*evaluation.tree, op))
				return ass::GeometryIssue{.target = target, .fields = op.writes & mask, .span = op.consumed, .reason = "inexact run binding"};
			written |= op.writes & mask;
		}
		if (auto issue = ass::GeometryRunConflict(evaluation, mask, reference ? &*reference : nullptr)) return issue;
		if (!reference) reference = std::move(evaluation.runs.front());
	}
	for (auto [key, value] : {std::pair{RotateZ, &base.angle}, {ScaleX, &base.scale_x}, {ScaleY, &base.scale_y},
			{BorderX, &base.border_x}, {BorderY, &base.border_y},
			{ShadowX, &base.shadow_x}, {ShadowY, &base.shadow_y}, {Blur, &base.blur}}) {
		if ((key & mask) == 0) continue;
		*value = reference->At(key).number.value();
		if (!WithinGeometryRange(*value))
			return ass::GeometryIssue{.target = ass::Target::Libass, .fields = key, .span = reference->text, .reason = "geometry outside supported range"};
	}
	return {};
}

bool ResolveDialogueOriginInfo(AssFile const& file, ass::LinePlacement const& placement,
							   AssDialogue const& line, int seed_time_ms,
							   int script_width, int script_height,
							   double& out_x, double& out_y) {
	if (placement.start) {
		// Sample the centisecond boundaries that the renderer receives in ASS.
		double const start = static_cast<int>(line.Start);
		auto const point = placement.At(seed_time_ms - start, static_cast<int>(line.End) - start);
		out_x = point.x;
		out_y = point.y;
		return true;
	}

	auto const *style = const_cast<AssFile&>(file).GetStyle(line.Style);
	auto const margins = style != nullptr ? ass::ResolveMargins(line.Margin, style->Margin) : line.Margin;
	int const keypad = placement.alignment.value_or(0);
	int const fallback = style != nullptr ? style->alignment : 2;
	int const alignment = keypad != 0 ? keypad : fallback;
	auto const point = ass::DefaultAnchor(script_width, script_height, alignment, margins);
	out_x = point.x;
	out_y = point.y;
	return true;
}

} // namespace

bool ResolveDialogueOrigin(AssFile const& file, AssDialogue const& line,
						   int seed_time_ms, int script_width,
						   int script_height, double& out_x, double& out_y) {
	return ResolveDialogueOriginInfo(file, ass::ReadSourcePlacement(line.Text.get()), line,
									 seed_time_ms, script_width, script_height,
									 out_x, out_y);
}

void FillApplyInputScriptResolution(ApplyPlanInput& input, AssFile const& file) {
	int w = 0, h = 0;
	file.GetResolution(ScriptResolutionType::PlayRes, w, h);
	input.script_width = std::max(1, w);
	input.script_height = std::max(1, h);
}

bool MotionTrackTimecodesMatch(agi::vfr::Framerate const& left, agi::vfr::Framerate const& right, int frame_count) {
	// IsVFR is the source representation (CFR vs a v2 table), not the
	// consumed frame timeline. A constant-rate file and a uniform v2 table
	// with the same boundaries must keep the session valid. FPSFraction is
	// kept so two rates that happen to agree on the sampled frames but
	// differ in the average used to extrapolate still mismatch.
	if (left.IsLoaded() != right.IsLoaded() || left.FPSFraction() != right.FPSFraction())
		return false;
	int const n = std::max(0, frame_count);
	for (int f = 0; f < n; ++f) {
		if (left.TimeAtFrame(f) != right.TimeAtFrame(f))
			return false;
	}
	// The final frame's end boundary: Apply reads TimeAtFrame(last, END) for
	// the domain end and the fade-out anchor, and that value is exactly
	// START(n) (identical midpoint formula in Framerate::TimeAtFrame), which
	// the loop above never reaches. Without this comparison a changed final
	// frame duration kept a stale session alive with mixed timelines.
	return left.TimeAtFrame(n, agi::vfr::Time::START) == right.TimeAtFrame(n, agi::vfr::Time::START);
}

MotionTrackSourceSnapshot CaptureMotionTrackSource(
	AssFile const& file,
	std::vector<AssDialogue *> const& lines,
	agi::vfr::Framerate const& timecodes,
	int video_frame_count) {
	MotionTrackSourceSnapshot snap{.script = ass::EditScript(file, lines), .timecodes = timecodes, .video_frame_count = video_frame_count};
	snap.lines.reserve(lines.size());
	for (auto *line : lines)
		if (line) snap.lines.emplace_back(*line);
	return snap;
}

bool MotionTrackSourceIsCurrent(
	AssFile const& file,
	MotionTrackSourceSnapshot const& expected,
	agi::vfr::Framerate const& timecodes) {
	if (!MotionTrackTimecodesMatch(expected, timecodes)) return false;
	std::string unused;
	return !ResolveMotionTrackSourceLines(const_cast<AssFile&>(file), expected, unused).empty();
}

std::vector<AssDialogue *> ResolveMotionTrackSourceLines(
	AssFile& file,
	MotionTrackSourceSnapshot const& expected,
	std::string& message) {
	if (expected.lines.empty()) {
		message = "no target lines were captured for this session";
		return {};
	}
	if (!expected.script.Matches(file)) {
		message = "subtitle file or a tracked style changed since Analyze; re-run Analyze";
		return {};
	}
	std::map<int, size_t> indices;
	for (size_t i = 0; i < expected.lines.size(); ++i) {
		if (!indices.emplace(expected.lines[i].id, i).second) {
			message = "duplicate target line in the Analyze snapshot";
			return {};
		}
	}
	std::vector<AssDialogue *> resolved(expected.lines.size());
	for (auto& event : file.Events) {
		auto const found = indices.find(event.Id);
		if (found == indices.end()) continue;
		auto const index = found->second;
		if (resolved[index] || !expected.lines[index].Matches(event)) {
			message = "a tracked line changed or has a duplicate ID; re-run Analyze";
			return {};
		}
		resolved[index] = &event;
	}
	if (std::ranges::find(resolved, nullptr) != resolved.end()) {
		message = "a tracked line is no longer in the file; re-run Analyze";
		return {};
	}
	return resolved;
}

bool MotionTrackContinueTargetsMatch(
	MotionTrackSourceSnapshot const& expected,
	std::vector<AssDialogue *> const& targets) {
	if (expected.lines.size() != targets.size())
		return false;
	for (size_t i = 0; i < targets.size(); ++i) {
		auto *line = targets[i];
		auto const& fp = expected.lines[i];
		if (!line
		    || !fp.SameIdentity(*line)
		    || line->Start.GetMillisecond() != fp.start_ms
		    || line->End.GetMillisecond() != fp.end_ms)
			return false;
	}
	return true;
}

bool MotionTrackTimecodesMatch(
	MotionTrackSourceSnapshot const& expected,
	agi::vfr::Framerate const& timecodes) {
	return MotionTrackTimecodesMatch(expected.timecodes, timecodes, expected.video_frame_count);
}

namespace {
constexpr ass::Fields similarity_axes = ass::field::RotateZ | ass::field::Scale;

std::string FormatCoord(double v, int decimals) {
	// Avoid serializing a rounded value as "-0"; ASS accepts it, but it is
	// noisy and can make generated motion tags needlessly hard to inspect.
	double const quantum = std::pow(10.0, -std::max(0, decimals));
	if (std::abs(v) < quantum * 0.5)
		v = 0.0;
	char buf[64];
	std::snprintf(buf, sizeof(buf), "%.*f", decimals, v);
	return buf;
}

// An uncovered prefix/suffix whose boundaries collapse onto the same ASS
// centisecond serializes as a zero-duration event carrying the original text,
// so the planner must not emit it. Skipping is seamless by construction: the
// adjacent covered part's boundary already rounds onto the line's own
// centisecond, so nothing renderable is lost. Mirrors the rounding of
// agi::Time::operator int(), which drives event serialization.
int CentisecondRounded(int ms) {
	auto time = agi::Time(ms);
	return GetAssDialogueTimesForOutput(time, time, AssTimeOutputMode::LegacyRounding).first;
}

// Local-linear (order-1 Savitzky-Golay) smoothing over a ±half_window frame
// window, applied inside one run so hold boundaries never mix tracked motion
// into a hold (or vice versa). Constant-velocity input reproduces exactly;
// white per-frame jitter shrinks by roughly 1/sqrt(window). Frames inside a
// run are contiguous integers, so the window is frame-indexed.
void SmoothRun(std::vector<ResolvedPoint>& pts, size_t i0, size_t i1,
			   int half_window) {
	if (half_window <= 0 || i1 - i0 + 1 < 3)
		return;
	int const f_first = pts[i0].frame;
	int const f_last = pts[i1].frame;
	std::vector<double> sx(i1 - i0 + 1), sy(i1 - i0 + 1);
	for (size_t i = i0; i <= i1; ++i) {
		int const f = pts[i].frame;
		int const lo = std::max(f - half_window, f_first);
		int const hi = std::min(f + half_window, f_last);
		// Least-squares line v = a + b*(g-f) over the window, evaluated at
		// f itself; the centred abscissa keeps the normal matrix small and
		// means a is already the wanted value.
		double n = 0, sg = 0, sgg = 0, sxs = 0, sys = 0, sgx = 0, sgy = 0;
		for (int g = lo; g <= hi; ++g) {
			ResolvedPoint const& p = pts[i0 + size_t(g - f_first)];
			double const dg = g - f;
			n += 1;
			sg += dg;
			sgg += dg * dg;
			sxs += p.x;
			sys += p.y;
			sgx += dg * p.x;
			sgy += dg * p.y;
		}
		double const den = n * sgg - sg * sg;
		double const bx = den > 1e-12 ? (n * sgx - sg * sxs) / den : 0.0;
		double const by = den > 1e-12 ? (n * sgy - sg * sys) / den : 0.0;
		sx[i - i0] = (sxs - bx * sg) / n;
		sy[i - i0] = (sys - by * sg) / n;
	}
	for (size_t i = i0; i <= i1; ++i) {
		if (pts[i].held)
			continue; // holds are constant by construction
		pts[i].x = sx[i - i0];
		pts[i].y = sy[i - i0];
	}
}

// Trajectory stabilization chain.
//
// Adapted from croni1012/Aegisub src/typesetting_auto_motion.cpp
// (ISC license) -- StabilisedPlanar: the
// upstream post-pass over tracked planar observations. Ported as pure
// functions over one hold-separated run of values:
//   1. angle unwrap (adjacent differences normalized into (-180, 180]),
//   2. median-of-3 smoothing (clamped edges; exact for monotone input),
//   3. a local quadratic fit over five frames,
//   4. seed-frame pinning (the reference observation is restored verbatim),
//   5. noise-floor flattening: a run whose total excursion and deviation from
//      the reference stay below the floor is pinned to the reference as pure
//      sensor noise.
// The existing local-linear SmoothRun / Savitzky-Golay pass is a separate
// feature (options.smooth_frames, Translation positions); this chain is
// applied before either the Compact fit or Exact emission.

// Step 1: returns the sequence with adjacent jumps of exactly +-360 deg
// removed so smoothing sees a continuous ramp.
std::vector<double> UnwrapDegrees(std::vector<double> const& v) {
	std::vector<double> out(v.size(), 0.0);
	double offset = 0.0;
	for (size_t i = 0; i < v.size(); ++i) {
		if (i > 0) {
			double const d = v[i] + offset - out[i - 1];
			if (d > 180.0)
				offset -= 360.0;
			else if (d < -180.0)
				offset += 360.0;
		}
		out[i] = v[i] + offset;
	}
	return out;
}

// Step 2: median of the clamped neighbourhood {i-1, i, i+1}.
std::vector<double> MedianSmooth3(std::vector<double> const& v) {
	if (v.size() < 3)
		return v;
	std::vector<double> out(v.size(), 0.0);
	for (size_t i = 0; i < v.size(); ++i) {
		double const a = v[i > 0 ? i - 1 : i];
		double const b = v[i];
		double const c = v[i + 1 < v.size() ? i + 1 : i];
		out[i] = std::max(std::min(a, b), std::min(std::max(a, b), c));
	}
	return out;
}

// Step 3: a centered Savitzky-Golay filter preserves accelerating pans and
// zooms. Limit its correction to the smaller adjacent step so the negative
// outer weights cannot introduce motion on either side of a still pose.
std::vector<double> SmoothMotion(std::vector<double> const& v) {
	std::vector<double> out = v;
	for (size_t i = 2; i + 2 < v.size(); ++i) {
		double const fit = (17 * v[i] + 12 * (v[i - 1] + v[i + 1]) - 3 * (v[i - 2] + v[i + 2])) / 35;
		double const limit = std::min(std::abs(v[i] - v[i - 1]), std::abs(v[i + 1] - v[i]));
		out[i] = std::clamp(fit, v[i] - limit, v[i] + limit);
	}
	return out;
}

// Steps 4 + 5 applied to one run: `seed_index` is the run-local index of the
// seed frame (-1 when the seed frame is outside this run). `floor` is in the
// value's own units; flattening compares relative deviation against the
// reference for ratio-like quantities (floor_is_ratio).
void StabilizeRun(std::vector<double>& v, int seed_index, double floor,
				  bool floor_is_ratio) {
	if (v.empty())
		return;
	int const ref_index = seed_index >= 0 && size_t(seed_index) < v.size() ? seed_index : 0;
	double const reference = v[size_t(ref_index)];
	// Ratio floors are meaningless against a zero reference (degenerate
	// style); fall back to absolute deviation there.
	bool const ratio = floor_is_ratio && std::abs(reference) > 1e-9;

	std::vector<double> const original = v;
	v = SmoothMotion(MedianSmooth3(v));

	// Pin the seed frame back to its exact observation: the seed pose is the
	// anchor everything else was tracked relative to.
	if (seed_index >= 0 && size_t(seed_index) < v.size())
		v[size_t(seed_index)] = original[size_t(seed_index)];

	// Noise floor: total excursion and deviation from the reference both
	// below the floor means the run is a noisy hold of the reference. For
	// ratio floors the excursion is a ratio too — an absolute range on a
	// ~100%-scale channel would never compare against a 0.012-style floor.
	auto const bounds = std::minmax_element(v.begin(), v.end());
	double const range = *bounds.second - *bounds.first;
	double const effective_range =
		ratio ? range / std::abs(reference) : range;
	double const ref_dev = ratio
							   ? std::max(std::abs(*bounds.first / reference - 1.0),
										  std::abs(*bounds.second / reference - 1.0))
							   : std::max(std::abs(*bounds.first - reference),
										  std::abs(*bounds.second - reference));
	if (effective_range < floor && ref_dev < floor)
		std::fill(v.begin(), v.end(), reference);
}

// Extracts one channel of a hold-separated run as a value sequence.
std::vector<double> ChannelOf(std::vector<ResolvedPoint> const& points,
							  std::pair<size_t, size_t> const& run,
							  double ResolvedPoint::*field) {
	std::vector<double> v(run.second - run.first + 1);
	for (size_t i = run.first; i <= run.second; ++i)
		v[i - run.first] = points[i].*field;
	return v;
}

// One emitted segment of the Compact fit: knots are sample indices, and the
// coordinates are FITTED knot positions (which adjacent pieces share exactly),
// not the sample values.
struct FitPiece {
	size_t i0 = 0, i1 = 0;
	double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
};

// Keep the existing pose accuracy independently of the position pixel budget.
// Pose curvature can require more transforms, but does not require more events:
// ASS supports a sequence of transforms alongside a single move.
constexpr double kCompactPoseAngleEpsilon = 0.05;
constexpr double kCompactPoseScaleEpsilon = 0.05;

double InterpolateByTime(double a, double b, int time_a, int time_b,
						 int time) {
	if (time_b <= time_a) {
		return a;
	}
	double const u = std::clamp(
		static_cast<double>(time - time_a) /
			static_cast<double>(time_b - time_a),
		0.0, 1.0);
	return a + ((b - a) * u);
}

// Unwrap the emitted angle sequence before Compact fitting. ASS renders
// angles modulo 360, but a raw -179 -> 179 pair would otherwise make a
// transform take the long way around.
void UnwrapCompactAngles(std::vector<ResolvedPoint>& points) {
	if (points.size() < 2) {
		return;
	}
	for (size_t i = 1; i < points.size(); ++i) {
		double delta = points[i].rot_deg - points[i - 1].rot_deg;
		while (delta > 180.0) {
			points[i].rot_deg -= 360.0;
			delta -= 360.0;
		}
		while (delta < -180.0) {
			points[i].rot_deg += 360.0;
			delta += 360.0;
		}
	}
}

constexpr std::array<double ResolvedPoint::*, 3> pose_channels{
	&ResolvedPoint::rot_deg, &ResolvedPoint::scale_pct_x, &ResolvedPoint::scale_pct_y};
constexpr std::array<double, 3> pose_tolerances{
	kCompactPoseAngleEpsilon, kCompactPoseScaleEpsilon, kCompactPoseScaleEpsilon};

double RoundedPose(double value, int decimals = 2) {
	auto const text = FormatCoord(value, decimals);
	double rounded = 0.0;
	std::from_chars(text.data(), text.data() + text.size(), rounded);
	return rounded;
}

struct SinglePoseFit {
	std::array<double, 3> first{}, last{};
	double acceleration = 1.0;
};

// This is an optional simplification of an already feasible scalar plan. A
// font/layout we cannot measure keeps the old plan, as does a curve which no
// tested single transform represents within the combined video-pixel budget.
std::optional<SinglePoseFit> FitSinglePoseByGeometry(
	AssFile const& file, std::vector<ResolvedPoint> const& points,
	FitPiece const& piece, ApplyPlanInput const& input,
	perspective::ForwardInput const& geometry, std::string const& position_tag,
	int event_start, int event_end) {
	int const first_time = input.timecodes.TimeAtFrame(points[piece.i0].frame);
	int const last_time = input.timecodes.TimeAtFrame(points[piece.i1].frame);
	if (last_time <= first_time || last_time <= event_start)
		return std::nullopt;
	struct Frame {
		double progress;
		perspective::Vec2 position;
		perspective::Quad target;
	};
	std::vector<Frame> frames;
	frames.reserve(piece.i1 - piece.i0 + 1);
	AssDialogue emitted;
	emitted.Start = event_start;
	emitted.End = event_end;
	ass::LinePlacement position_info;
	position_info.Consume(position_tag);
	auto sample_time = [&](ResolvedPoint const& point) {
		return input.timecodes.TimeAtFrame(point.frame);
	};
	auto const visible_begin = std::ranges::lower_bound(points, event_start, {}, sample_time);
	auto const visible_end = std::ranges::lower_bound(points, event_end, {}, sample_time);
	// At high frame rates, centisecond event rounding can give this event
	// samples outside its original knot indices. Validate all visible frames.
	for (auto it = visible_begin; it != visible_end; ++it) {
		auto const& point = *it;
		int const time = input.timecodes.TimeAtFrame(point.frame);
		auto state = geometry.state;
		state.position = {.x = point.x, .y = point.y};
		state.rotation_z = point.rot_deg;
		state.scale_x = point.scale_pct_x;
		state.scale_y = point.scale_pct_y;
		auto const target = perspective::ForwardQuad(geometry, state);
		if (!target)
			return std::nullopt;
		double x = 0.0, y = 0.0;
		if (!ResolveDialogueOriginInfo(file, position_info, emitted, time,
									   input.script_width, input.script_height, x, y))
			return std::nullopt;
		frames.push_back({.progress = std::clamp(static_cast<double>(time - first_time) / (last_time - first_time), 0.0, 1.0),
						  .position = {.x = x, .y = y},
						  .target = target.quad});
	}
	if (frames.empty())
		return std::nullopt;

	perspective::ForwardInput candidate_geometry = geometry;
	perspective::OutputCoordinateMapping const mapping{
		.scale_x = static_cast<double>(input.storage_width) / input.script_width,
		.scale_y = static_cast<double>(input.storage_height) / input.script_height};
	auto error = [&](SinglePoseFit const& fit) {
		double worst = 0.0;
		for (auto const& frame : frames) {
			double const u = std::pow(frame.progress, fit.acceleration);
			auto& state = candidate_geometry.state;
			state.position = frame.position;
			state.rotation_z = fit.first[0] + (fit.last[0] - fit.first[0]) * u;
			state.scale_x = fit.first[1] + (fit.last[1] - fit.first[1]) * u;
			state.scale_y = fit.first[2] + (fit.last[2] - fit.first[2]) * u;
			auto const residual = perspective::MeasurePerspectiveResidual(candidate_geometry, frame.target, mapping);
			if (!residual)
				return std::numeric_limits<double>::infinity();
			worst = std::max(worst, residual.max_error);
		}
		return worst;
	};
	SinglePoseFit endpoints;
	for (size_t c = 0; c < pose_channels.size(); ++c) {
		endpoints.first[c] = RoundedPose(points[piece.i0].*pose_channels[c]);
		endpoints.last[c] = RoundedPose(points[piece.i1].*pose_channels[c]);
	}
	auto constant = endpoints;
	constant.last = constant.first;
	if (error(constant) <= input.options.compact_epsilon)
		return constant;

	// Keep nearly constant channels at the reference pose instead of animating
	// tiny measured rotations alongside a real zoom. The geometry check, not
	// this scalar proposal, decides whether that omission is actually safe.
	auto simplified = endpoints;
	for (size_t c = 0; c < pose_channels.size(); ++c) {
		bool flat = true;
		for (size_t i = piece.i0; i <= piece.i1; ++i)
			flat = flat && std::abs(points[i].*pose_channels[c] - endpoints.first[c]) <= pose_tolerances[c];
		if (flat)
			simplified.last[c] = simplified.first[c];
	}
	if (error(simplified) <= input.options.compact_epsilon)
		return simplified;
	if (simplified.last != endpoints.last && error(endpoints) <= input.options.compact_epsilon)
		return endpoints;

	for (int attempt = 0; attempt < 2; ++attempt) {
		if (attempt == 1 && simplified.last == endpoints.last)
			break;
		auto fit = attempt == 0 ? simplified : endpoints;
		// A log-space regression proposes the common exponent. Weight by each
		// channel's excursion so a near-zero angle cannot dominate a real zoom.
		double numerator = 0.0, denominator = 0.0;
		for (size_t i = piece.i0 + 1; i < piece.i1; ++i) {
			double const u = static_cast<double>(input.timecodes.TimeAtFrame(points[i].frame) - first_time) / (last_time - first_time);
			if (u <= 0.0 || u >= 1.0)
				continue;
			double const log_u = std::log(u);
			for (size_t c = 0; c < pose_channels.size(); ++c) {
				double const delta = fit.last[c] - fit.first[c];
				if (delta == 0.0)
					continue;
				double const v = (points[i].*pose_channels[c] - fit.first[c]) / delta;
				if (v <= 0.0 || v >= 1.0)
					continue;
				numerator += delta * delta * log_u * std::log(v);
				denominator += delta * delta * log_u * log_u;
			}
		}
		if (denominator == 0.0)
			continue;
		double const estimate = numerator / denominator;
		if (!std::isfinite(estimate) || estimate <= 0.0)
			continue;
		auto trial = [&](double log_acceleration) {
			fit.acceleration = std::round(std::exp(log_acceleration) * 1e6) / 1e6;
			return fit.acceleration > 0.0 && std::isfinite(fit.acceleration)
					   ? error(fit)
					   : std::numeric_limits<double>::infinity();
		};
		double const center = std::log(estimate);
		if (trial(center) <= input.options.compact_epsilon)
			return fit;
		// Bounded local minimax refinement; failure simply keeps the proven
		// multi-transform plan. No accuracy contract depends on convergence.
		double lo = center - std::numbers::ln2, hi = center + std::numbers::ln2;
		constexpr double ratio = 0.6180339887498949;
		double left = hi - ratio * (hi - lo), right = lo + ratio * (hi - lo);
		double left_error = trial(left);
		if (left_error <= input.options.compact_epsilon)
			return fit;
		double right_error = trial(right);
		if (right_error <= input.options.compact_epsilon)
			return fit;
		for (int iteration = 0; iteration < 24; ++iteration) {
			if (left_error < right_error) {
				hi = right;
				right = left;
				right_error = left_error;
				left = hi - ratio * (hi - lo);
				left_error = trial(left);
			}
			else {
				lo = left;
				left = right;
				left_error = right_error;
				right = lo + ratio * (hi - lo);
				right_error = trial(right);
			}
			if (std::min(left_error, right_error) <= input.options.compact_epsilon)
				return fit;
		}
	}
	return std::nullopt;
}

std::string CompactPoseTags(std::vector<ResolvedPoint> const& points,
							FitPiece const& position, agi::vfr::Framerate const& timecodes,
							int event_start, int event_end, std::array<double, 3> const& style, bool inline_rotation, bool inline_scale,
							AssFile const& file, ApplyPlanInput const& input, std::optional<perspective::ForwardInput> const& geometry,
							std::string const& position_tag, std::vector<PlannedPose>& poses) {
	std::vector<PoseSample> samples(position.i1 - position.i0 + 1);
	for (size_t i = 0; i < samples.size(); ++i) {
		auto const& point = points[position.i0 + i];
		samples[i].time = timecodes.TimeAtFrame(point.frame);
		for (size_t c = 0; c < pose_channels.size(); ++c) {
			samples[i].values[c] = point.*pose_channels[c];
			samples[i].written[c] = RoundedPose(samples[i].values[c]);
		}
	}
	auto const pieces = FitPosePieces(samples, pose_tolerances);
	auto elapsed = [&](size_t index) { return samples[index].time - event_start; };
	if (pieces.size() > 1 && geometry) {
		if (auto const fit = FitSinglePoseByGeometry(file, points, position, input, *geometry,
													 position_tag, event_start, event_end)) {
			poses.push_back({.values = fit->first});
			if (fit->last != fit->first)
				poses.push_back({.values = fit->last, .start_ms = elapsed(0), .end_ms = elapsed(samples.size() - 1),
					.acceleration = fit->acceleration});
		}
	}
	if (poses.empty()) {
		auto values = [&](size_t index) {
			auto const& pose = samples[index].written;
			return std::array{pose[0], pose[1], pose[2]};
		};
		size_t initial = 0;
		for (auto const& piece : pieces) {
			if (elapsed(piece.i1) > 0) break;
			initial = piece.i1;
		}
		poses.push_back({.values = values(initial)});
		for (auto const& piece : pieces) {
			if (elapsed(piece.i1) <= 0 || piece.i0 == piece.i1) continue;
			auto const target = values(piece.i1);
			if (target == poses.back().values) continue;
			// Retain negative starts: rebasing a power curve changes its acceleration.
			poses.push_back({.values = target, .start_ms = elapsed(piece.i0), .end_ms = elapsed(piece.i1),
				.acceleration = piece.acceleration});
		}
	}
	constexpr std::array<std::string_view, 3> names{"\\frz", "\\fscx", "\\fscy"};
	std::string tags;
	for (size_t i = 0; i < poses.size(); ++i) {
		auto const& pose = poses[i];
		if (i) {
			tags += "\\t(" + std::to_string(pose.start_ms) + "," + std::to_string(pose.end_ms) + ",";
			if (pose.acceleration != 1.0) tags += FormatCoord(pose.acceleration, 6) + ",";
		}
		for (size_t c = 0; c < names.size(); ++c) {
			bool const explicit_base = !i && (c == 0 ? inline_rotation : inline_scale);
			if (explicit_base || pose.values[c] != (i ? poses[i - 1].values[c] : style[c]))
				tags += std::string(names[c]) + FormatCoord(pose.values[c], 2);
		}
		if (i) tags += ')';
	}
	return tags;
}

struct FittedKnots {
	std::vector<double> x, y;
};

// Solves both axes of the continuous piecewise-linear least-squares fit.
// `knots` are ascending sample indices; the unknowns are the knot values, the
// basis functions are the hats over adjacent knot times, so the normal
// matrix is tridiagonal (symmetric positive definite; Thomas, no pivoting)
// and position continuity between segments holds by construction. Timecodes
// are cached once per run, and both axes share assembly and factorization.
FittedKnots FitKnotPositions(std::vector<ResolvedPoint> const& points,
							 std::vector<size_t> const& knots, std::vector<int> const& times) {
	size_t const K = knots.size();
	std::vector<double> diag(K, 0.0), off(K - 1, 0.0);
	FittedKnots fit{.x = std::vector<double>(K), .y = std::vector<double>(K)};
	size_t seg = 0;
	for (size_t s = knots.front(); s <= knots.back(); ++s) {
		while (knots[seg + 1] < s)
			++seg;
		int const time = times[s - knots.front()];
		int const ta = times[knots[seg] - knots.front()];
		int const tb = times[knots[seg + 1] - knots.front()];
		double wa = 1.0, wb = 0.0;
		if (tb > ta) {
			wb = static_cast<double>(time - ta) / static_cast<double>(tb - ta);
			wa = 1.0 - wb;
		}
		diag[seg] += wa * wa;
		diag[seg + 1] += wb * wb;
		off[seg] += wa * wb;
		fit.x[seg] += wa * points[s].x;
		fit.x[seg + 1] += wb * points[s].x;
		fit.y[seg] += wa * points[s].y;
		fit.y[seg + 1] += wb * points[s].y;
	}
	// Adjacent runs share the authored key. Eliminate its known position
	// from the neighbouring equation before solving the tridiagonal system.
	auto pin = [&](size_t k, size_t neighbour) {
		auto const& point = points[knots[k]];
		if (!point.repair_key) return;
		auto& coupling = off[std::min(k, neighbour)];
		fit.x[neighbour] -= coupling * point.x;
		fit.y[neighbour] -= coupling * point.y;
		coupling = 0;
		diag[k] = 1;
		fit.x[k] = point.x;
		fit.y[k] = point.y;
	};
	pin(0, 1);
	pin(K - 1, K - 2);
	for (size_t i = 1; i < K; ++i) {
		double const m = off[i - 1] / diag[i - 1];
		diag[i] -= m * off[i - 1];
		fit.x[i] -= m * fit.x[i - 1];
		fit.y[i] -= m * fit.y[i - 1];
	}
	fit.x[K - 1] /= diag[K - 1];
	fit.y[K - 1] /= diag[K - 1];
	for (size_t i = K - 1; i-- > 0;) {
		fit.x[i] = (fit.x[i] - off[i] * fit.x[i + 1]) / diag[i];
		fit.y[i] = (fit.y[i] - off[i] * fit.y[i + 1]) / diag[i];
	}
	return fit;
}

// Max storage-space deviation of the samples from the fitted spline over
// `knots`; optionally reports the worst sample index.
double MaxDeviation(std::vector<ResolvedPoint> const& points,
					std::vector<size_t> const& knots,
					FittedKnots const& fit, std::vector<int> const& times,
					double inv_scale_x, double inv_scale_y,
					size_t *worst = nullptr) {
	double worst_d = -1.0;
	size_t worst_s = knots.front();
	size_t seg = 0;
	for (size_t s = knots.front(); s <= knots.back(); ++s) {
		while (knots[seg + 1] < s)
			++seg;
		int const time = times[s - knots.front()];
		int const ta = times[knots[seg] - knots.front()];
		int const tb = times[knots[seg + 1] - knots.front()];
		double wa = 1.0, wb = 0.0;
		if (tb > ta) {
			wb = static_cast<double>(time - ta) / static_cast<double>(tb - ta);
			wa = 1.0 - wb;
		}
		double const ex = fit.x[seg] * wa + fit.x[seg + 1] * wb;
		double const ey = fit.y[seg] * wa + fit.y[seg + 1] * wb;
		double const d = std::hypot(
			(points[s].x - ex) * inv_scale_x,
			(points[s].y - ey) * inv_scale_y);
		if (d > worst_d) {
			worst_d = d;
			worst_s = s;
		}
	}
	if (worst)
		*worst = worst_s;
	return worst_d;
}

// Least squares can fail a maximum-error budget even when another single
// segment fits. Project its endpoints onto each sample's storage-pixel error
// disk before adding knots. This bounded search only proposes a candidate;
// failure to converge leaves the existing partitioner unchanged.
std::optional<FittedKnots> FitSinglePositionCandidate(
	std::vector<ResolvedPoint> const& points, std::vector<size_t> const& knots,
	FittedKnots const& least_squares, std::vector<int> const& times,
	double eps_storage, double inv_scale_x, double inv_scale_y) {
	double const duration = static_cast<double>(times.back()) - times.front();
	if (points[knots.front()].repair_key || points[knots.back()].repair_key || eps_storage <= 0.0 || duration <= 0.0)
		return std::nullopt;
	// Any feasible line differs from the chord through the observed endpoints
	// by at most epsilon. A sample more than 2*epsilon from that chord therefore
	// proves this run needs more than one segment, avoiding futile iterations.
	for (size_t s = knots.front() + 1; s < knots.back(); ++s) {
		double const u = (times[s - knots.front()] - times.front()) / duration;
		double const dx = (points[s].x - (1.0 - u) * points[knots.front()].x - u * points[knots.back()].x) * inv_scale_x;
		double const dy = (points[s].y - (1.0 - u) * points[knots.front()].y - u * points[knots.back()].y) * inv_scale_y;
		if (std::hypot(dx, dy) > 2.0 * eps_storage)
			return std::nullopt;
	}
	auto candidate = least_squares;
	// Project just inside the budget so convergence at a disk boundary does
	// not depend on floating-point equality. Acceptance still uses the exact
	// original budget, including the caller's coordinate-rounding reserve.
	double const radius = eps_storage * (1.0 - 1e-6);
	for (int iteration = 0; iteration < 128; ++iteration) {
		for (size_t s = knots.front(); s <= knots.back(); ++s) {
			double const wb = (times[s - knots.front()] - times.front()) / duration;
			double const wa = 1.0 - wb;
			double const dx = (wa * candidate.x[0] + wb * candidate.x[1] - points[s].x) * inv_scale_x;
			double const dy = (wa * candidate.y[0] + wb * candidate.y[1] - points[s].y) * inv_scale_y;
			double const distance = std::hypot(dx, dy);
			if (distance <= radius)
				continue;
			double const correction = (1.0 - radius / distance) / (wa * wa + wb * wb);
			candidate.x[0] -= wa * correction * dx / inv_scale_x;
			candidate.x[1] -= wb * correction * dx / inv_scale_x;
			candidate.y[0] -= wa * correction * dy / inv_scale_y;
			candidate.y[1] -= wb * correction * dy / inv_scale_y;
		}
		if (MaxDeviation(points, knots, candidate, times, inv_scale_x, inv_scale_y) <= eps_storage)
			return candidate;
	}
	return std::nullopt;
}

// An endpoint interpolant supplies a feasible starting partition. Splitting
// all curved pieces before the first spline refit avoids repeatedly solving
// the whole run as one knot at a time is added to a long curved trajectory.
std::vector<size_t> InitialCompactKnots(
	std::vector<ResolvedPoint> const& points,
	std::pair<size_t, size_t> const& run, std::vector<int> const& times,
	double eps_storage, double inv_scale_x, double inv_scale_y) {
	std::vector<size_t> knots{run.first};
	std::vector<std::pair<size_t, size_t>> pending{run};
	while (!pending.empty()) {
		auto const [first, last] = pending.back();
		pending.pop_back();
		double worst_error = eps_storage;
		size_t worst = first;
		for (size_t i = first + 1; i < last; ++i) {
			double const x = InterpolateByTime(points[first].x, points[last].x,
											   times[first - run.first], times[last - run.first],
											   times[i - run.first]);
			double const y = InterpolateByTime(points[first].y, points[last].y,
											   times[first - run.first], times[last - run.first],
											   times[i - run.first]);
			double const error = std::hypot((points[i].x - x) * inv_scale_x,
											(points[i].y - y) * inv_scale_y);
			if (error > worst_error) {
				worst = i;
				worst_error = error;
			}
		}
		if (worst == first) {
			knots.push_back(last);
		}
		else {
			pending.emplace_back(worst, last);
			pending.emplace_back(first, worst);
		}
	}
	return knots;
}

// Adaptive fit over one forced run: start with a single segment, solve for
// knot values, and add knots at the frame of maximum deviation — measured in
// storage pixels, so the threshold means on-screen error — until EVERY frame
// is within `eps_storage` or every frame is a knot (the exact interpolant,
// which the loop reaches first for finite data). When the worst frame is
// already a knot, the nearest non-knot neighbour is added instead:
// least-squares residuals peak at knots, and only added freedom next to them
// can shrink those.
//
// If both the least-squares line and a bounded single-segment feasibility
// search fail, seed the refinement with a feasible interpolant
// instead of growing every curved region serially. Keep that interpolant as
// a fallback: least-squares minimizes total error, not the maximum, so fitting
// and pruning must never leave more events than that already feasible fit.
// A backward-elimination pass then greedily drops every interior knot whose
// removal keeps all frames within eps. The forward loop alone over-splits
// badly on curved paths (residuals shuffle around as knots are added, so it
// keeps adding until nearly every frame is a knot); pruning that feasible
// set reduces unnecessary knots while retaining the per-frame epsilon
// guarantee. The endpoint fallback also keeps that guarantee by construction.
std::vector<FitPiece> FitRunPieces(std::vector<ResolvedPoint> const& points,
								   std::pair<size_t, size_t> const& run,
								   double eps_storage, double inv_scale_x,
								   double inv_scale_y,
								   agi::vfr::Framerate const& timecodes) {
	std::vector<FitPiece> pieces;
	size_t const n = run.second - run.first + 1;
	if (n < 2) {
		FitPiece solo;
		solo.i0 = solo.i1 = run.first;
		solo.x0 = solo.x1 = points[run.first].x;
		solo.y0 = solo.y1 = points[run.first].y;
		pieces.push_back(solo);
		return pieces;
	}

	std::vector<int> times(n);
	for (size_t i = run.first; i <= run.second; ++i)
		times[i - run.first] = timecodes.TimeAtFrame(points[i].frame);
	std::vector<size_t> knots{run.first, run.second};
	std::vector<size_t> initial_knots;
	FittedKnots fit;
	auto is_knot = [&](size_t s) {
		return std::ranges::binary_search(knots, s);
	};
	while (true) {
		fit = FitKnotPositions(points, knots, times);
		size_t worst = run.first;
		double const worst_d =
			MaxDeviation(points, knots, fit, times, inv_scale_x, inv_scale_y,
						 &worst);
		if (worst_d <= eps_storage || knots.size() >= n)
			break;
		if (initial_knots.empty()) {
			if (auto single = FitSinglePositionCandidate(points, knots, fit, times,
														 eps_storage, inv_scale_x, inv_scale_y)) {
				fit = std::move(*single);
				break;
			}
			initial_knots = InitialCompactKnots(points, run, times,
												eps_storage, inv_scale_x, inv_scale_y);
			if (initial_knots.size() > knots.size()) {
				knots = initial_knots;
				continue;
			}
		}
		size_t add = worst;
		if (is_knot(worst)) {
			// The worst frame is itself a knot: its least-squares residual
			// can only shrink by giving the fit more freedom next to it, so
			// add the nearest frame that is not a knot yet.
			add = SIZE_MAX;
			for (size_t r = 1; r <= n; ++r) {
				if (worst >= run.first + r && !is_knot(worst - r)) {
					add = worst - r;
					break;
				}
				if (worst + r <= run.second && !is_knot(worst + r)) {
					add = worst + r;
					break;
				}
			}
			if (add == SIZE_MAX)
				break; // every frame is a knot already
		}
		knots.insert(std::ranges::lower_bound(knots, add), add);
	}

	bool removed_any = true;
	while (removed_any && knots.size() > 2) {
		removed_any = false;
		size_t k = 1;
		while (k + 1 < knots.size()) {
			std::vector<size_t> cand(knots);
			cand.erase(cand.begin() + k);
			auto candidate_fit = FitKnotPositions(points, cand, times);
			if (MaxDeviation(points, cand, candidate_fit, times, inv_scale_x,
							 inv_scale_y) <= eps_storage) {
				knots = std::move(cand);
				fit = std::move(candidate_fit);
				removed_any = true;
				// A new knot slides into slot k; try it too.
			}
			else {
				++k;
			}
		}
	}

	if (!initial_knots.empty() && initial_knots.size() < knots.size()) {
		knots = std::move(initial_knots);
		fit.x.resize(knots.size());
		fit.y.resize(knots.size());
		for (size_t k = 0; k < knots.size(); ++k) {
			fit.x[k] = points[knots[k]].x;
			fit.y[k] = points[knots[k]].y;
		}
	}

	for (size_t k = 0; k + 1 < knots.size(); ++k) {
		FitPiece p;
		p.i0 = knots[k];
		p.i1 = knots[k + 1];
		p.x0 = fit.x[k];
		p.y0 = fit.y[k];
		p.x1 = fit.x[k + 1];
		p.y1 = fit.y[k + 1];
		pieces.push_back(p);
	}
	return pieces;
}

bool RequiresShapeEdit(ApplyPlanInput const& input, size_t index) {
	if (auto layout = input.layouts.find(index); layout != input.layouts.end()) {
		auto const& m = layout->second.matrix;
		if (m[0] != 1 || m[4] != 1 || m[8] != 1 || m[1] != 0 || m[3] != 0 || m[6] != 0 || m[7] != 0)
			return true;
	}
	if (auto repair = input.repairs.find(index); repair != input.repairs.end()) {
		for (auto const& [frame, quad] : repair->second)
			for (auto point : quad)
				if (point.x != quad.front().x || point.y != quad.front().y) return true;
	}
	return false;
}

struct LineTiming {
	int start, end;
	FrameInterval frames;
};

LineTiming ResolveLineTiming(AssDialogue const& line, ApplyPlanInput const& input) {
	auto const [start, end] = GetAssDialogueTimesForOutput(line.Start, line.End, AssTimeOutputMode::LegacyRounding);
	LineTiming timing{.start = start, .end = end};
	if (end > start) {
		timing.frames.first = input.timecodes.FrameAtTime(start, agi::vfr::Time::START);
		timing.frames.last = input.timecodes.FrameAtTime(end, agi::vfr::Time::END);
	}
	return timing;
}

// Apply the same calibrated curve as Auto Blur to the actual ASS events.
// Event times have already been rounded and geometry may have split the line.
bool ApplyDefocus(AssFile const& file, ApplyPlanInput const& input, PlannedLine& line, ass::Snapshot const& source) {
	using namespace video_analysis;
	int width = 0, height = 0;
	file.GetResolution(ScriptResolutionType::LayoutRes, width, height);
	auto const evaluated = ass::Evaluate(source, {.target = ass::Target::Libass, .relative_ms = 0});
	if (evaluated.runs.empty()) throw std::invalid_argument("missing_blur_base");
	double const base = evaluated.runs.front().blur.number.value_or(0);
	Settings settings{.base = base, .scale = BlurScale(height, input.storage_height)};
	bool checked = false;
	bool blurred = false;
	for (auto& part : line.parts) {
		if (!part.covered) continue;
		int const start = CentisecondRounded(part.start_ms), end = CentisecondRounded(part.end_ms);
		int const first = std::max(input.direction_domain.first, input.timecodes.FrameAtTime(start, agi::vfr::START));
		int const last = std::min(input.direction_domain.last, input.timecodes.FrameAtTime(end, agi::vfr::END));
		if (last < first) continue;
		std::vector<Sample> samples;
		samples.reserve(last - first + 1);
		bool changed = false;
		for (int frame = first; frame <= last; ++frame) {
			auto const *pose = FindSample(input.samples, frame);
			bool const measured = pose && pose->status == TrackStatus::Ok && pose->defocus >= 0;
			if (measured && pose->defocus > 0) changed = true;
			samples.push_back({.frame = frame, .ms = input.timecodes.TimeAtFrame(frame),
				.fit = {.width = measured ? pose->defocus : 0, .failure = measured ? Failure::None : Failure::Outside}});
		}
		if (!changed) continue;
		if (!checked) {
			// Check the authored tags before rebasing can turn an animation into a constant.
			(void)ass::PreviewBlurCurve(source, line.source->End - line.source->Start, base, {}, false);
			checked = true;
		}
		auto const tree = ass::ParseDialogueText(part.text);
		if (input.options.scale_blur) {
			auto const scaled = ass::Evaluate(tree, {.target = ass::Target::Libass, .relative_ms = 0});
			if (scaled.runs.empty()) throw std::invalid_argument("missing_blur_base");
			settings.base = scaled.runs.front().blur.number.value_or(0);
		}
		auto curve = BuildCurve(samples, start, end, settings);
		if (curve.changed) {
			part.text = PreviewCurve(tree, curve, samples, start, end, false)->Source();
			blurred = true;
		}
	}
	return blurred;
}

void SplitDefocus(AssFile const& file, PlannedLine& line, ass::Snapshot const& source) {
	using namespace video_analysis;
	auto const *style = const_cast<AssFile&>(file).GetStyle(line.source->Style);
	if (!style) throw std::invalid_argument("missing_style");
	auto const reference = ass::Evaluate(source, {.target = ass::Target::Libass, .event = {.border = style->outline_w}, .relative_ms = 0});
	if (std::ranges::none_of(reference.runs, [](auto const& run) { return run.x.number != 0 || run.y.number != 0; })) return;
	if (style->borderstyle != 1) throw std::invalid_argument("layer_conflict");
	// Check surviving commands before rebasing can turn a transform into a constant.
	(void)Split(source);
	for (auto& part : line.parts) {
		if (!part.covered) continue;
		auto [outline, fill] = Split(ass::ParseDialogueText(part.text));
		part.text = outline->Source();
		part.fill_text = fill->Source();
	}
}

MotionTrackApplyPlan BuildLinePlan(AssFile const& file, AssDialogue *line, ApplyPlanInput const& input, LineTiming timing,
								   size_t index, bool geometry, ass::EventCapture *definitions, ass::Snapshot& animation_source) {
	MotionTrackApplyPlan plan;
	bool const similarity = input.model == TrackModel::Similarity;
	double const scale_x =
		double(input.script_width) / double(input.storage_width);
	double const scale_y =
		double(input.script_height) / double(input.storage_height);
	// Compact's deviation threshold is defined in storage pixels; deviations
	// are measured in script space, so convert per axis for the comparison.
	double const inv_scale_x = 1.0 / scale_x;
	double const inv_scale_y = 1.0 / scale_y;

	// \fad composition (options.apply_fad): project the session-detected
	// interval's full-visibility boundaries once per plan, with the event
	// semantics BuildAssFadeTiming uses for its event bounds -- a frame is
	// fully displayed over its [START, END) window, so the visibility
	// plateau is exactly [START(fade-in full), END(fade-out full)]. Each
	// applied line then clamps these global anchors into its OWN [Start,
	// End] (below): the old composition derived the durations from the
	// fitted event span while Start/End stayed the source line's, so a line
	// shorter than / offset from the fitted ramp got wrong, even spurious,
	// fades.
	struct FadeAnchors {
		bool has_in = false;
		int in_full_ms = 0; // visibility reaches the plateau at this time
		bool has_out = false;
		int out_full_ms = 0; // visibility starts dropping at this time
	};
	FadeAnchors fade_anchors;
	bool const fade_active =
		input.options.apply_fad && input.fade_interval && (input.fade_interval->fade_in.detected || input.fade_interval->fade_out.detected);
	if (fade_active) {
		auto const& interval = *input.fade_interval;
		if (interval.fade_in.detected) {
			fade_anchors.has_in = true;
			fade_anchors.in_full_ms = input.timecodes.TimeAtFrame(
				interval.fade_in.full_visibility_frame,
				agi::vfr::Time::START);
		}
		if (interval.fade_out.detected) {
			fade_anchors.has_out = true;
			fade_anchors.out_full_ms = input.timecodes.TimeAtFrame(
				interval.fade_out.full_visibility_frame,
				agi::vfr::Time::END);
		}
	}

	auto const [line_start, line_end, frames] = timing;
	if (line_end > line_start) {
		// Endpoints clamp independently. The clock preflight only checks the intersection.
		int const lf = std::clamp(frames.first, 0, input.video_frame_count - 1);
		int const ll = std::clamp(frames.last, 0, input.video_frame_count - 1);

		FrameInterval domain;
		domain.first = std::max(lf, input.direction_domain.first);
		domain.last = std::min(ll, input.direction_domain.last);
		if (domain.first > domain.last) return {.status = ApplyPlanStatus::Ok};

		int const dom_start_ms = std::max(
			line_start,
			input.timecodes.TimeAtFrame(domain.first, agi::vfr::Time::START));
		int const dom_end_ms = std::min(
			line_end,
			input.timecodes.TimeAtFrame(domain.last, agi::vfr::Time::END));
		if (dom_end_ms <= dom_start_ms) return {.status = ApplyPlanStatus::Ok};

		auto const source = ass::ParseDialogueText(line->Text.get());
		ass::Fields axes = 0;
		if (similarity) {
			if (!geometry) axes = similarity_axes;
			if (input.options.mode == ApplyMode::Exact) {
				if (input.options.scale_border) axes |= ass::field::Border;
				if (input.options.scale_shadow) axes |= ass::field::Shadow;
				if (input.options.scale_blur) axes |= ass::field::Blur;
			}
		}
		// Diagnose the authored bytes before rebasing can shift or replace them.
		auto const pose = ass::BindPose(source, ass::field::Position | axes);
		if (pose.issue) {
			plan.diagnostic.reason = ApplyFailure::SourceGeometry;
			plan.geometry_issue = pose.issue;
			plan.message = pose.issue->Describe();
			return plan;
		}
		int duration = line_end - line_start;
		animation_source = source;
		ass::SourceAnimation animation(source, duration);
		if (fade_active) {
			// Claim the original representation before a completed transform
			// becomes static. Rebind only the surviving source commands.
			animation_source = ass::PreviewRemoveFade({.source = source, .duration = duration, .leading_alpha = true}, {}, source);
			if (animation_source->Source() != source->Source()) animation = ass::SourceAnimation(animation_source, duration);
		}
		auto part_source = [&](int start, bool keep_move) {
			return animation.Rebase(CentisecondRounded(start) - line_start, keep_move);
		};
		auto const placement = ass::ReadSourcePlacement(line->Text.get());
		SimilarityBase base;
		ass::Fields written = 0;
		if (axes) {
			if (definitions == nullptr) {
				throw std::logic_error("missing similarity style index");
			}
			if (auto issue = ResolveSimilarityBase(*line, source, axes, *definitions, base, written)) {
				plan.diagnostic.reason = ApplyFailure::SourceGeometry;
				plan.geometry_issue = issue;
				plan.message = issue->Describe();
				return plan;
			}
		}
		// The full geometry writer handles origins and clips after this
		// planner has resolved temporal coverage and per-frame boundaries.

		double origin_x = 0.0, origin_y = 0.0;
		if (!ResolveDialogueOriginInfo(file, placement, *line, input.seed_time_ms,
									   input.script_width, input.script_height,
									   origin_x, origin_y)) {
			// Every \move spelling resolves (reversed windows are swapped
			// in the scanner, and the whole-event fallback covers
			// everything else), so this is an invariant guard rather than
			// a per-line rejection path: if it ever fires, bail loudly
			// instead of applying from a defaulted origin.
			plan.status = ApplyPlanStatus::InvalidInput;
			plan.diagnostic.reason = ApplyFailure::Position;
			plan.message = "line position could not be resolved";
			return plan;
		}

		// A constant layout changes the seed anchor, so it must participate in
		// the same position stabilization as an equivalent source placement.
		auto const layout = input.layouts.find(index);
		if (!geometry && layout != input.layouts.end()) {
			origin_x += layout->second.matrix[2] * scale_x;
			origin_y += layout->second.matrix[5] * scale_y;
		}

		// Base for similarity tag emission: \frz/\fscx/\fscy REPLACE the
		// style values, so the styled look must be composed in. Inline tags
		// override the style and become the effective base, so user styling
		// survives the apply.
		double style_scale_x = 100.0, style_scale_y = 100.0, style_angle = 0.0;
		bool const inline_frz = (written & ass::field::RotateZ) != 0;
		bool const inline_scale = (written & ass::field::Scale) != 0;
		double style_outline_w = 0.0, style_shadow_w = 0.0;
		if (similarity) {
			if (AssStyle const *st =
					const_cast<AssFile&>(file).GetStyle(line->Style)) {
				style_scale_x = st->scalex;
				style_scale_y = st->scaley;
				style_angle = st->angle;
				style_outline_w = st->outline_w;
				style_shadow_w = st->shadow_w;
			}
		}

		// Resolves one sample into the line anchor's script-space position
		// (and, for similarity, the emitted transform values). Translation
		// moves the anchor by the trajectory delta; similarity carries the
		// anchor with the full pose — its offset from the ROI seed center is
		// rotated and scaled about the current center, so a subtitle placed
		// off-center on the object stays glued to it as the object turns.
		auto resolve_point = [&](TrackSample const& s, int frame,
								 bool held) {
			ResolvedPoint p;
			p.frame = frame;
			p.sample = &s;
			p.held = held;
			if (geometry && !similarity) {
				p.x = s.center_x * scale_x;
				p.y = s.center_y * scale_y;
				return p;
			}
			if (!similarity) {
				p.x = origin_x + (s.center_x - input.origin_center_x) * scale_x;
				p.y = origin_y + (s.center_y - input.origin_center_y) * scale_y;
				return p;
			}
			auto const pose = input.options.channels.Select(s.transform);
			double const m00 = pose.matrix[0];
			double const m01 = pose.matrix[1];
			double const m10 = pose.matrix[3];
			double const m11 = pose.matrix[4];
			// Full geometry transports the entire seed plane, including its layout,
			// so filter the tracking center and the relative pose in that case.
			double const ox = geometry ? 0.0 : origin_x / scale_x - input.origin_center_x;
			double const oy = geometry ? 0.0 : origin_y / scale_y - input.origin_center_y;
			p.x = (s.center_x + m00 * ox + m01 * oy) * scale_x;
			p.y = (s.center_y + m10 * ox + m11 * oy) * scale_y;
			double const theta_cw = std::atan2(m10, m00);
			// \frz and the style Angle are counterclockwise-positive degrees;
			// theta is clockwise-positive in the Y-down image space, so they
			// compose with opposite signs.
			p.rot_deg = base.angle - (theta_cw * 180.0 / std::numbers::pi);
			// Local stretch the transform applies along the script axes at
			// the anchor: |M * e_x| and |M * e_y| of the seed-relative linear
			// part. Uniform (== scale) for a similarity pose; carried per
			// axis so border/shadow/blur growth composes with anisotropic
			// bases.
			// Adapted from croni1012/Aegisub src/typesetting_motion.cpp
			// (ISC license) -- growth.
			p.growth_x = std::hypot(m00, m10);
			p.growth_y = std::hypot(m01, m11);
			return p;
		};

		std::vector<ResolvedPoint> points;
		std::vector<UncoveredRange> uncovered, held;
		auto append = [](std::vector<UncoveredRange>& ranges, int frame) {
			if (!ranges.empty() && ranges.back().last == frame - 1)
				ranges.back().last = frame;
			else
				ranges.push_back({.first = frame, .last = frame});
		};
		auto const anchors = input.options.hold_missing ? input.direction_domain : input.decode_interval;
		auto const coverage = ResolveCoverage(input.samples, anchors, domain, input.options.hold_missing);
		for (int f = domain.first; f <= domain.last; ++f) {
			auto const *sample = coverage[f - domain.first];
			if (!sample) {
				append(uncovered, f);
				continue;
			}
			bool const holding = sample->frame != f;
			if (holding) append(held, f);
			points.push_back(resolve_point(*sample, f, holding));
		}
		if (!held.empty()) plan.held.push_back({.source = line, .ranges = std::move(held)});
		if (!uncovered.empty()) {
			plan.status = ApplyPlanStatus::IncompleteCoverage;
			plan.diagnostic = {.reason = ApplyFailure::MissingFrames, .frame = uncovered.front().first};
			plan.uncovered.push_back({.source = line, .ranges = std::move(uncovered)});
			return plan;
		}

		// Split points into forced runs at hold boundaries (held <-> tracked
		// transitions): segments must never interpolate across a gap hold.
		std::vector<std::pair<size_t, size_t>> runs;
		size_t run_start = 0;
		for (size_t i = 1; i < points.size(); ++i) {
			bool const boundary =
				points[i].held != points[i - 1].held;
			if (boundary) {
				runs.emplace_back(run_start, i - 1);
				run_start = i;
			}
		}
		runs.emplace_back(run_start, points.size() - 1);

		// Optional local-linear smoothing inside each run, before any
		// simplification sees the points. Position-only by construction —
		// smoothing a similarity pose would desynchronize position from
		// rotation/scale, so it stays a Translation feature.
		if (input.model == TrackModel::Translation)
			for (auto const& run : runs)
				SmoothRun(points, run.first, run.second,
						  input.options.smooth_frames);

		// Filter before fitting Compact output. Never smooth across hold boundaries.
		if ((input.model == TrackModel::Translation || similarity) && input.options.stabilization.enable) {
			auto const& stab = input.options.stabilization;
			int const seed_frame = std::clamp(
				input.timecodes.FrameAtTime(input.seed_time_ms),
				domain.first, domain.last);
			for (auto const& run : runs) {
				if (points[run.first].held)
					continue;
				size_t const n = run.second - run.first + 1;
				if (n < 2)
					continue;
				int seed_index = -1;
				for (size_t i = run.first; i <= run.second; ++i)
					if (points[i].frame == seed_frame)
						seed_index = int(i - run.first);

				// Unwrap-then-stabilize for the angle channel; the emitted
				// \frz stays rendering-equivalent modulo 360 deg.
				auto stabilize_channel = [&](double ResolvedPoint::*field,
											 double floor, bool ratio) {
					std::vector<double> v = ChannelOf(points, run, field);
					if (field == &ResolvedPoint::rot_deg)
						v = UnwrapDegrees(v);
					StabilizeRun(v, seed_index, floor, ratio);
					for (size_t i = run.first; i <= run.second; ++i)
						points[i].*field = v[i - run.first];
				};

				if (similarity) {
					stabilize_channel(&ResolvedPoint::rot_deg,
									  stab.angle_floor_deg, false);
					stabilize_channel(&ResolvedPoint::growth_x,
									  stab.scale_floor, true);
					stabilize_channel(&ResolvedPoint::growth_y,
									  stab.scale_floor, true);
				}
				stabilize_channel(&ResolvedPoint::x, stab.position_floor_storage_px * scale_x, false);
				stabilize_channel(&ResolvedPoint::y, stab.position_floor_storage_px * scale_y, false);
			}
		}
		if (similarity) {
			// A similarity has one zoom. Apply it to the styled scales only after
			// filtering, so the glyphs and their effects follow the same motion.
			for (auto& point : points) {
				point.scale_pct_x = base.scale_x * point.growth_x;
				point.scale_pct_y = base.scale_y * point.growth_x;
			}
			if (input.options.mode == ApplyMode::Compact) UnwrapCompactAngles(points);
		}

		if (similarity && std::ranges::any_of(points, [](ResolvedPoint const& point) {
				return !std::ranges::all_of(pose_channels, [&](auto channel) { return WithinGeometryRange(point.*channel); });
			})) {
			plan.status = ApplyPlanStatus::InvalidInput;
			plan.diagnostic.reason = ApplyFailure::Range;
			plan.message = "Similarity exceeds the supported rotation or scale range";
			return plan;
		}

		// Apply time-local corrections only after filtering the trajectory.
		auto const repair = input.repairs.find(index);
		bool const edited = layout != input.layouts.end() || repair != input.repairs.end();
		if (repair != input.repairs.end()) {
			auto const& keys = repair->second;
			for (auto const& point : points)
				if (point.held && !(input.options.hold_missing && keys.contains(point.frame))
					&& std::ranges::any_of(RepairOffset(keys, point.frame, input.timecodes),
						[](auto const& offset) { return offset.x != 0 || offset.y != 0; })) {
					plan.diagnostic = {.reason = ApplyFailure::HeldRepair, .frame = point.frame};
					plan.message = "split the repair interval at held frames";
					return plan;
				}
		}
		if (!geometry && edited) {
			for (auto& point : points) {
				if (repair != input.repairs.end()) {
					point.repair_key = repair->second.contains(point.frame);
					auto delta = RepairOffset(repair->second, point.frame, input.timecodes).front();
					if (similarity) {
						auto const& m = point.sample->transform.matrix;
						delta = {.x = m[0] * delta.x + m[1] * delta.y, .y = m[3] * delta.x + m[4] * delta.y};
					}
					point.x += delta.x * scale_x;
					point.y += delta.y * scale_y;
				}
				if (!WithinGeometryRange(point.x) || !WithinGeometryRange(point.y)) {
					plan.diagnostic = {.reason = ApplyFailure::Range, .frame = point.frame};
					plan.message = "edited position exceeds the supported range";
					return plan;
				}
			}
		}

		std::vector<FitPiece> pieces;
		if (geometry || input.options.mode == ApplyMode::Exact) {
			// Merge consecutive frames whose rounded values coincide, but
			// never across a hold boundary: the forced runs are hard cut
			// points for fitting, so nothing interpolates across a gap hold.
			// Similarity groups additionally require the rounded pose
			// (\frz/\fscx/\fscy) to match.
			auto rounded2 = [](double v) {
				return std::round(v * 100.0) / 100.0;
			};
			auto same_rounded = [&](size_t a, size_t b) {
				if (geometry)
					return false;
				int const decimals = input.options.position_decimals;
				bool const same_pos =
					FormatCoord(points[a].x, decimals) == FormatCoord(points[b].x, decimals) &&
					FormatCoord(points[a].y, decimals) == FormatCoord(points[b].y, decimals);
				if (!same_pos || !similarity)
					return same_pos;
				return rounded2(points[a].rot_deg) == rounded2(points[b].rot_deg) && rounded2(points[a].scale_pct_x) == rounded2(points[b].scale_pct_x) && rounded2(points[a].scale_pct_y) == rounded2(points[b].scale_pct_y);
			};
			for (auto const& run : runs) {
				size_t group_start = run.first;
				for (size_t i = run.first + 1; i <= run.second; ++i) {
					if (!same_rounded(i, i - 1)) {
						FitPiece p;
						p.i0 = group_start;
						p.i1 = i - 1;
						p.x0 = p.x1 = points[group_start].x;
						p.y0 = p.y1 = points[group_start].y;
						pieces.push_back(p);
						group_start = i;
					}
				}
				FitPiece p;
				p.i0 = group_start;
				p.i1 = run.second;
				p.x0 = p.x1 = points[group_start].x;
				p.y0 = p.y1 = points[group_start].y;
				pieces.push_back(p);
			}
		}
		else {
			// Continuous piecewise-linear least-squares fit per forced run:
			// each segment is uniform-velocity, adjacent segments share their
			// boundary position exactly (no artificial velocity steps at
			// simplification vertices), and knots are added until the
			// storage-space deviation is within the threshold.
			// Each rounded endpoint can move by half a coordinate quantum on
			// both axes. Reserve that storage-space error before fitting; when
			// it consumes the budget, try an exact fit and validate its emitted
			// coordinates below, since integral positions may still be exact.
			double const rounding_error = 0.5 * std::pow(10.0, -input.options.position_decimals) *
										  std::hypot(inv_scale_x, inv_scale_y);
			double const fit_epsilon = std::max(0.0, input.options.compact_epsilon - rounding_error);
			// Keep the filtered trajectory continuous, then split fitting at authored keys.
			if (repair != input.repairs.end()) {
				std::vector<std::pair<size_t, size_t>> split;
				for (auto const& run : runs) {
					auto start = run.first;
					for (auto i = start + 1; i < run.second; ++i) {
						if (!points[i].repair_key) continue;
						split.emplace_back(start, i);
						start = i;
					}
					split.emplace_back(start, run.second);
				}
				runs = std::move(split);
			}
			for (auto const& run : runs) {
				auto run_pieces = FitRunPieces(
					points, run, fit_epsilon,
					inv_scale_x, inv_scale_y, input.timecodes);
				pieces.insert(pieces.end(),
							  std::make_move_iterator(run_pieces.begin()),
							  std::make_move_iterator(run_pieces.end()));
			}
		}

		PlannedLine pl(*line);
		std::optional<perspective::ForwardInput> compact_geometry;
		if (!geometry && similarity && input.options.mode == ApplyMode::Compact) {
			double max_scale_x = 0.0;
			for (auto const& point : points)
				max_scale_x = std::max({max_scale_x, point.scale_pct_x, RoundedPose(point.scale_pct_x)});
			compact_geometry = PrepareCompactGeometry(file, *line, input, max_scale_x, pl.measured_bounds);
		}

		// Assemble parts: optional preserved prefix, covered pieces, optional
		// preserved suffix.
		int cursor = dom_start_ms;
		if (CentisecondRounded(dom_start_ms) > CentisecondRounded(line_start)) {
			PlannedLinePart prefix;
			prefix.start_ms = line_start;
			prefix.end_ms = dom_start_ms;
			prefix.text = part_source(prefix.start_ms, true);
			prefix.covered = false;
			pl.parts.push_back(std::move(prefix));
		}

		// Hold boundaries split fitting runs. Compare the generated static pose
		// before rebasing source animations, whose local times necessarily differ.
		// Adapted from croni1012/Aegisub src/typesetting_motion.cpp (ISC license).
		std::string previous_position, previous_pose;
		auto extend_previous = [&](PlannedLinePart const& part, std::string const& position, std::string const& pose) {
			if (input.options.mode != ApplyMode::Exact) return false;
			if (!pl.parts.empty() && pl.parts.back().covered && pl.parts.back().end_ms == part.start_ms &&
				previous_position == position && previous_pose == pose) {
				auto& previous = pl.parts.back();
				previous.end_ms = part.end_ms;
				previous.x1 = part.x1;
				previous.y1 = part.y1;
				return true;
			}
			previous_position = position;
			previous_pose = pose;
			return false;
		};

		auto append_effects = [&](ResolvedPoint const& pt, std::string& transforms) {
			// Border/shadow/blur growth compensation: scale the composed
			// base (style + inline override) with the transform's local
			// stretch so outline width, shadow distance and blur radius
			// follow the object as it zooms. Negative shadow offsets need
			// axis tags even when equal because scalar shadow clamps to zero.
			// A family is emitted unless the rounded compensated value
			// equals both the composed base and the style default:
			// identity transforms and zero bases emit nothing (the
			// pre-feature output is unchanged), while a value that came
			// from an inline override is always re-emitted compensated,
			// so a leftover override can never swallow the compensation.
			// Adapted from croni1012/Aegisub src/typesetting_motion.cpp
			// (ISC license) --
			// growth compensation.
			ass::Fields replace = 0;
			double const growth_geo = std::sqrt(
				std::max(0.0, pt.growth_x * pt.growth_y));
			auto scaled_differs = [](double base, double growth,
									 double style_default) {
				return FormatCoord(base * growth, 2) != FormatCoord(base, 2) || FormatCoord(base, 2) != FormatCoord(style_default, 2);
			};
			auto emit_pair = [&](double x, double y, double style, ass::Fields fields, std::string_view both, std::string_view horizontal, std::string_view vertical) {
				if (x == y && x >= 0) {
					if (!scaled_differs(x, growth_geo, style)) return;
					transforms += both;
					transforms += FormatCoord(x * growth_geo, 2);
				}
				else {
					if (!scaled_differs(x, pt.growth_x, style) && !scaled_differs(y, pt.growth_y, style)) return;
					transforms += horizontal;
					transforms += FormatCoord(x * pt.growth_x, 2);
					transforms += vertical;
					transforms += FormatCoord(y * pt.growth_y, 2);
				}
				replace |= fields;
			};
			if (input.options.scale_border)
				emit_pair(base.border_x, base.border_y, style_outline_w, ass::field::Border, "\\bord", "\\xbord", "\\ybord");
			if (input.options.scale_shadow)
				emit_pair(base.shadow_x, base.shadow_y, style_shadow_w, ass::field::Shadow, "\\shad", "\\xshad", "\\yshad");
			if (input.options.scale_blur && scaled_differs(base.blur, growth_geo, 0.0)) {
				transforms += "\\blur" + FormatCoord(base.blur * growth_geo, 2);
				replace |= ass::field::Blur;
			}
			return replace;
		};

		for (size_t p = 0; p < pieces.size(); ++p) {
			auto const& piece = pieces[p];
			PlannedLinePart part;
			part.start_ms = p == 0 ? dom_start_ms
								   : input.timecodes.TimeAtFrame(points[piece.i0].frame,
																 agi::vfr::Time::START);
			part.end_ms = p + 1 == pieces.size()
							  ? dom_end_ms
							  : input.timecodes.TimeAtFrame(points[piece.i1].frame + 1,
															agi::vfr::Time::START);
			part.start_ms = std::clamp(part.start_ms, cursor, dom_end_ms);
			part.end_ms = std::clamp(part.end_ms, part.start_ms, dom_end_ms);
			cursor = part.end_ms;
			if (geometry) {
				// The geometry planner supplies the seed anchor and solves the final pose.
				part.covered = true;
				part.text = part_source(part.start_ms, false);
				if (axes) {
					std::string effects;
					if (auto fields = append_effects(points[piece.i0], effects)) {
						auto const bound = ass::BindPose(ass::ParseDialogueText(std::move(part.text)), fields);
						part.text = ass::RewritePose(bound, {.replace = fields, .run = effects, .order = ass::PoseUpdate::Order::After}).text;
					}
				}
				pl.parts.push_back(std::move(part));
				continue;
			}
			// Preserve the plan's raw frame boundaries while using ASS's
			// centisecond event clock for Compact windows and knot rebasing.
			bool const compact = input.options.mode == ApplyMode::Compact;
			int const event_start_ms = compact ? CentisecondRounded(part.start_ms) : part.start_ms;
			int const event_end_ms = compact ? CentisecondRounded(part.end_ms) : part.end_ms;

			if (similarity &&
				input.options.mode == ApplyMode::Compact) {
				// Position curvature alone determines event boundaries. Pose may
				// use one accelerated transform or a sequence within this event.
				ResolvedPoint const& first = points[piece.i0];
				ResolvedPoint const& last = points[piece.i1];
				int const ta = input.timecodes.TimeAtFrame(first.frame);
				int const tb = input.timecodes.TimeAtFrame(last.frame);
				int const dur = event_end_ms - event_start_ms;
				int const t1 = std::clamp(
					ta - event_start_ms, 0, std::max(0, dur - 1));
				int const t2 = std::clamp(
					tb - event_start_ms, t1 + 1, std::max(t1 + 1, dur));

				int const dec = input.options.position_decimals;
				double const ex0 = InterpolateByTime(
					piece.x0, piece.x1, ta, tb, event_start_ms);
				double const ey0 = InterpolateByTime(
					piece.y0, piece.y1, ta, tb, event_start_ms);
				double const ex1 = piece.x1;
				double const ey1 = piece.y1;
				std::string position_tag;
				if (FormatCoord(ex0, dec) == FormatCoord(ex1, dec) &&
					FormatCoord(ey0, dec) == FormatCoord(ey1, dec)) {
					position_tag = "\\pos(" + FormatCoord(ex0, dec) + "," +
								   FormatCoord(ey0, dec) + ")";
				}
				else {
					part.move_start_ms = t1;
					part.move_end_ms = t2;
					position_tag = "\\move(" + FormatCoord(ex0, dec) + "," +
								   FormatCoord(ey0, dec) + "," + FormatCoord(ex1, dec) +
								   "," + FormatCoord(ey1, dec) + "," + std::to_string(t1) +
								   "," + std::to_string(t2) + ")";
				}

				auto const pose_tags = CompactPoseTags(points, piece, input.timecodes,
													   event_start_ms, event_end_ms, {style_angle, style_scale_x, style_scale_y}, inline_frz, inline_scale,
													   file, input, compact_geometry, position_tag, part.poses);
				part.text = ass::RewritePlacement(part_source(part.start_ms, false), position_tag, pose_tags, similarity_axes);
				part.covered = true;
				part.x0 = ex0;
				part.y0 = ey0;
				part.x1 = ex1;
				part.y1 = ey1;
				pl.parts.push_back(std::move(part));
				continue;
			}

			if (similarity) {
				// Exact parts are static by construction: one constant pose
				// per part. Transform tags are emitted only when they carry
				// information — identity tracked pose with no inline base
				// renders correctly from the style alone, so a pure
				// translation yields plain \pos parts (the inline tags were
				// stripped, so an inline base is always re-emitted).
				ResolvedPoint const& pt = points[piece.i0];
				auto rounded2 = [](double v) {
					return std::round(v * 100.0) / 100.0;
				};
				bool const emit_frz =
					inline_frz || rounded2(pt.rot_deg) != rounded2(style_angle);
				bool const emit_scale =
					inline_scale || rounded2(pt.scale_pct_x) != rounded2(style_scale_x) || rounded2(pt.scale_pct_y) != rounded2(style_scale_y);
				int const dec_s = input.options.position_decimals;
				std::string const pos_tag =
					"\\pos(" + FormatCoord(pt.x, dec_s) + "," + FormatCoord(pt.y, dec_s) + ")";
				std::string transforms;
				if (emit_frz)
					transforms += "\\frz" + FormatCoord(pt.rot_deg, 2);
				if (emit_scale)
					transforms += "\\fscx" + FormatCoord(pt.scale_pct_x, 2) + "\\fscy" + FormatCoord(pt.scale_pct_y, 2);

				ass::Fields const replace = similarity_axes | append_effects(pt, transforms);

				part.x0 = part.x1 = pt.x;
				part.y0 = part.y1 = pt.y;
				part.covered = true;
				if (extend_previous(part, pos_tag, transforms)) continue;
				part.poses.push_back({.values = {emit_frz ? RoundedPose(pt.rot_deg) : style_angle,
					emit_scale ? RoundedPose(pt.scale_pct_x) : style_scale_x,
					emit_scale ? RoundedPose(pt.scale_pct_y) : style_scale_y}});
				part.text = ass::RewritePlacement(part_source(part.start_ms, false), pos_tag, transforms, replace);
				pl.parts.push_back(std::move(part));
				continue;
			}

			// The tag endpoints are the fitted spline evaluated at the part's
			// own time boundaries. The previous part owns the shared knot's
			// frame (rendering its position at that frame's timecode), so
			// this part starts one frame boundary later and must begin from
			// the spline value THERE — starting from the knot value would lag
			// the trajectory by a full frame at every part boundary.
			int const ta = input.timecodes.TimeAtFrame(points[piece.i0].frame);
			int const tb = input.timecodes.TimeAtFrame(points[piece.i1].frame);
			auto spline_at = [&](int t_ms, double ka, double kb) {
				double const u = tb > ta
									 ? std::clamp(double(t_ms - ta) / double(tb - ta), 0.0, 1.0)
									 : 0.0;
				return ka + (kb - ka) * u;
			};
			double const ex0 = spline_at(event_start_ms, piece.x0, piece.x1);
			double const ey0 = spline_at(event_start_ms, piece.y0, piece.y1);
			double const ex1 = piece.x1; // t2 below anchors on tb exactly
			double const ey1 = piece.y1;

			int const dec = input.options.position_decimals;
			std::string const x0s = FormatCoord(ex0, dec);
			std::string const y0s = FormatCoord(ey0, dec);
			std::string tag;
			if (input.options.mode == ApplyMode::Exact || (FormatCoord(ex0, dec) == FormatCoord(ex1, dec) && FormatCoord(ey0, dec) == FormatCoord(ey1, dec))) {
				tag = "\\pos(" + x0s + "," + y0s + ")";
			}
			else {
				// The endpoint anchors land on the frames the endpoints were
				// sampled at (a frame renders at its EXACT timecode), with an
				// explicit window: libass -- and ResolveDialogueOrigin above
				// -- reads a window with ANY positive bound as explicit, so
				// t1 = 0 with a positive t2 is honored and emitted verbatim.
				// Only a window with BOTH bounds non-positive would degrade
				// to the whole event.
				int const dur = event_end_ms - event_start_ms;
				int const t1 = std::clamp(
					ta - event_start_ms, 0, std::max(0, dur - 1));
				int const t2 = std::clamp(
					tb - event_start_ms, t1 + 1, std::max(t1 + 1, dur));
				part.move_start_ms = t1;
				part.move_end_ms = t2;
				tag = "\\move(" + x0s + "," + y0s + "," + FormatCoord(ex1, dec) + "," + FormatCoord(ey1, dec) + "," + std::to_string(t1) + "," + std::to_string(t2) + ")";
			}
			part.covered = true;
			part.x0 = ex0;
			part.y0 = ey0;
			part.x1 = ex1;
			part.y1 = ey1;
			if (extend_previous(part, tag, {})) continue;
			part.text = ass::RewritePlacement(part_source(part.start_ms, false), tag);
			pl.parts.push_back(std::move(part));
		}

		if (CentisecondRounded(dom_end_ms) > CentisecondRounded(cursor)) {
			// Defensive: rounding clamps should make this unreachable, but a
			// trailing filler keeps the timeline seamless. A sub-centisecond
			// filler is dropped for the same reason as the prefix/suffix
			// slivers.
			PlannedLinePart tail;
			tail.start_ms = cursor;
			tail.end_ms = dom_end_ms;
			tail.text = part_source(tail.start_ms, true);
			tail.covered = false;
			pl.parts.push_back(std::move(tail));
		}
		if (CentisecondRounded(line_end) > CentisecondRounded(dom_end_ms)) {
			PlannedLinePart suffix;
			suffix.start_ms = dom_end_ms;
			suffix.end_ms = line_end;
			suffix.text = part_source(suffix.start_ms, true);
			suffix.covered = false;
			pl.parts.push_back(std::move(suffix));
		}

		// Per-part fade slicing (options.apply_fad): the dialog turns each
		// planned part into a SEPARATE ASS event, and an event's fade
		// windows are relative to its own duration -- so a \fad composed
		// against the whole line span would land its fade-out inside the
		// first part's short window while the later parts pop back in fully
		// opaque. Instead the interval's ramps, clamped into the LINE's own
		// [Start, End] (never moved), define one global alpha curve, and
		// every covered part receives the \fade that reproduces that curve
		// over the part's local time [0, part_end - part_start].
		if (fade_active && !pl.parts.empty()) {
			// Line-level durations: the global anchors clamped into the
			// line's span and rounded with RoundAssFadeTimingToCentisecond's
			// conventions (which also enforce fade_in + fade_out <= the
			// line duration, so the two ramps can never overlap).
			auto const line_timing =
				RoundAssFadeTimingToCentiseconds(
					AssFadeTiming{.start_ms = line_start, .end_ms = line_end, .fade_in_ms = fade_anchors.has_in ? fade_anchors.in_full_ms - line_start : 0, .fade_out_ms = fade_anchors.has_out ? line_end - fade_anchors.out_full_ms : 0});
			int const fade_in_ms = line_timing.fade_in_ms;
			int const fade_out_ms = line_timing.fade_out_ms;
			int const ramp_in_end = line_start + fade_in_ms;
			int const ramp_out_start = line_end - fade_out_ms;

			// Global curve alpha (ASS units: 0 opaque .. 255 transparent) at
			// absolute time t: 0 (or the curve's mid-ramp value) while the
			// fade-in ramp climbs to full visibility, fully opaque through
			// the plateau, then down to fully transparent at line End.
			auto alpha_at = [&](int t) {
				double visibility = 1.0;
				if (fade_in_ms > 0 && t < ramp_in_end)
					visibility = double(t - line_start) / fade_in_ms;
				else if (fade_out_ms > 0 && t > ramp_out_start)
					visibility = double(line_end - t) / fade_out_ms;
				return int(std::lround((1.0 - visibility) * 255.0));
			};

			for (auto& part : pl.parts) {
				// Original fades were stripped above; only covered parts
				// receive a new slice of the detected session fade.
				if (!part.covered)
					continue;

				int const dur = part.end_ms - part.start_ms;
				if (dur <= 0)
					continue;
				// Ramp breakpoints clamped into the part's local window and
				// rounded with the same centisecond conventions (the
				// normalization inside clamps them into [0, dur] and keeps
				// t2 <= t3). t1 is always 0 and t4 always the duration: the
				// ramps are clamped into the line's span and the covered
				// parts tile a subset of it.
				auto const part_timing =
					RoundAssFadeTimingToCentiseconds(
						AssFadeTiming{.start_ms = part.start_ms, .end_ms = part.end_ms, .fade_in_ms = ramp_in_end - part.start_ms, .fade_out_ms = part.end_ms - ramp_out_start});
				int const dur_cs =
					part_timing.end_ms - part_timing.start_ms;
				int const t2 = part_timing.fade_in_ms;
				int const t3 = dur_cs - part_timing.fade_out_ms;

				int a1 = alpha_at(part.start_ms);
				int a3 = alpha_at(part.end_ms);
				int a2 = 0; // the fully-visible plateau level
				if (t2 >= dur_cs)
					a2 = a3; // window entirely inside the fade-in ramp: the
							 // rendered start->plateau ramp must end at the
							 // curve's own value at the part end
				else if (t3 <= 0)
					a2 = a1; // window entirely inside the fade-out ramp: the
							 // rendered plateau->end ramp must start at the
							 // curve's own value at the part start
				if (a1 == 0 && a2 == 0 && a3 == 0)
					continue; // plateau-only part: nothing to reproduce

				// Endpoints no renderer can observe (a1 only renders before
				// t2, a3 only after t3) are normalized to the canonical
				// fully-transparent 255, so a window covering the line's
				// whole curve collapses to the simple \fad(in,out) form.
				if (t2 <= 0)
					a1 = 255;
				if (t3 >= dur_cs)
					a3 = 255;

				if (dur_cs <= 0) continue;
				auto tree = ass::ParseDialogueText(part.text);
				ass::FadeGrant grant{.source = tree, .duration = dur_cs};
				if (a1 == 255 && a2 == 0 && a3 == 255)
					part.text = ass::PreviewFullFade(grant, {}, tree, t2, dur_cs - t3).text;
				else
					part.text = ass::PreviewFade(grant, {}, tree, {.values = {a1, a2, a3, 0, t2, t3, dur_cs}, .status = ass::FadeStatus::Resolved})->Source();
			}
		}

		if (!geometry && (edited || input.options.mode == ApplyMode::Compact)) {
			bool const exact = input.options.mode == ApplyMode::Exact;
			double const budget = exact ? 0.05 : input.options.compact_epsilon;
			// Validate what ASS actually renders after fitting, splitting,
			// time quantization and coordinate serialization. Walk both sorted
			// sequences together and parse each emitted part only once.
			size_t part_index = 0;
			bool parsed_part = false;
			AssDialogue emitted(static_cast<AssDialogueBase const&>(*line));
			ass::LinePlacement emitted_info;
			int const rendered_start = CentisecondRounded(dom_start_ms);
			int const rendered_end = CentisecondRounded(dom_end_ms);
			for (auto const& point : points) {
				int const time = input.timecodes.TimeAtFrame(point.frame);
				if (time < rendered_start || time >= rendered_end)
					continue;
				while (part_index < pl.parts.size() && time >= CentisecondRounded(pl.parts[part_index].end_ms)) {
					++part_index;
					parsed_part = false;
				}
				if (part_index >= pl.parts.size() || !pl.parts[part_index].covered ||
					time < CentisecondRounded(pl.parts[part_index].start_ms)) {
					plan.status = ApplyPlanStatus::InvalidInput;
					plan.diagnostic = {.reason = ApplyFailure::CoverageMismatch, .frame = point.frame};
					plan.message = "Event timing cannot cover every tracked frame after ASS rounding";
					return plan;
				}
				if (!parsed_part) {
					auto const& part = pl.parts[part_index];
					emitted.Start = CentisecondRounded(part.start_ms);
					emitted.End = CentisecondRounded(part.end_ms);
					emitted_info = ass::ReadSourcePlacement(part.text);
					parsed_part = true;
				}
				double x = 0, y = 0;
				bool const resolved = ResolveDialogueOriginInfo(file, emitted_info, emitted,
																time, input.script_width, input.script_height, x, y);
				double const error = std::hypot((x - point.x) * inv_scale_x,
												(y - point.y) * inv_scale_y);
				if (!resolved || !std::isfinite(error) || error > budget) {
					plan.status = ApplyPlanStatus::InvalidInput;
					plan.diagnostic = {.reason = resolved ? ApplyFailure::Budget : ApplyFailure::Position, .frame = point.frame};
					if (resolved) {
						plan.diagnostic.error = error;
						plan.diagnostic.budget = budget;
					}
					plan.message = exact ? "Exact output exceeds the pixel error budget; increase Position decimals"
						: "Compact output exceeds the pixel error budget; increase Position decimals or Compact error";
					return plan;
				}
			}
		}

		plan.lines.push_back(std::move(pl));
		if (geometry) {
			return FinishGeometryPlan(file, input, index, points, {.x = origin_x, .y = origin_y},
				placement.start ? source : nullptr, *definitions, std::move(plan));
		}
	}
	plan.status = ApplyPlanStatus::Ok;
	return plan;
}
} // namespace

ass::LinePlacement PlannedLinePart::PreviewPlacement(int decimals) const {
	ass::LinePlacement placement;
	placement.start = ass::LinePlacement::Point{.x = RoundedPose(x0, decimals), .y = RoundedPose(y0, decimals)};
	if (move_end_ms > 0)
		placement.motion = ass::LinePlacement::Motion{.end = {.x = RoundedPose(x1, decimals), .y = RoundedPose(y1, decimals)},
			.start_ms = move_start_ms, .end_ms = move_end_ms};
	return placement;
}

MotionTrackApplyPlan BuildApplyPlan(AssFile const& file,
									std::vector<AssDialogue *> const& targets, ApplyPlanInput const& input) {
	auto invalid = [](ApplyFailure reason, std::string message, std::optional<size_t> line = {}, int frame = -1) {
		MotionTrackApplyPlan result;
		result.status = ApplyPlanStatus::InvalidInput;
		result.diagnostic = {.reason = reason, .line = line, .frame = frame};
		result.message = std::move(message);
		return result;
	};
	if (input.model != TrackModel::Translation && input.model != TrackModel::Similarity &&
		input.model != TrackModel::Affine && input.model != TrackModel::Homography) {
		MotionTrackApplyPlan result;
		result.status = ApplyPlanStatus::UnsupportedModel;
		result.diagnostic.reason = ApplyFailure::Unsupported;
		result.message = "unknown motion tracking model";
		return result;
	}
	if (input.video_frame_count <= 0 || !input.timecodes.IsLoaded())
		return invalid(ApplyFailure::InvalidInput, "motion tracking requires video frames and loaded timecodes");
	if (input.storage_width <= 0 || input.storage_height <= 0 ||
		input.script_width <= 0 || input.script_height <= 0)
		return invalid(ApplyFailure::InvalidInput, "missing resolution information");
	if (!std::isfinite(input.origin_center_x) || !std::isfinite(input.origin_center_y))
		return invalid(ApplyFailure::InvalidInput, "motion tracking origin must be finite");
	if (input.options.mode != ApplyMode::Compact && input.options.mode != ApplyMode::Exact)
		return invalid(ApplyFailure::Unsupported, "unknown motion tracking apply mode");
	if (input.options.position_decimals < 0 || input.options.position_decimals > 6)
		return invalid(ApplyFailure::InvalidInput, "position precision must be between zero and six decimal places");
	if (input.options.mode == ApplyMode::Compact &&
		(!std::isfinite(input.options.compact_epsilon) || input.options.compact_epsilon < 0))
		return invalid(ApplyFailure::InvalidInput, "Compact error must be finite and non-negative");
	MotionTrackApplyPlan result;
	result.status = ApplyPlanStatus::Ok;
	std::optional<ass::EventCapture> definitions;
	for (auto const& [index, keys] : input.repairs) {
		if (index >= targets.size() || keys.empty() || keys.begin()->first < 0 || keys.rbegin()->first >= input.video_frame_count)
			return invalid(ApplyFailure::InvalidRepair, "invalid repair interval", index);
		// A frame edit at the video boundary has no outside neighbor to pin.
		bool const pin_first = keys.begin()->first > 0;
		bool const pin_last = keys.rbegin()->first + 1 < input.video_frame_count;
		if (keys.size() <= static_cast<size_t>(pin_first + pin_last))
			return invalid(ApplyFailure::InvalidRepair, "missing repair key", index);
		for (auto const& [frame, quad] : keys) {
			for (auto const& point : quad) {
				if (!std::isfinite(point.x) || !std::isfinite(point.y)) return invalid(ApplyFailure::InvalidRepair, "invalid repair offset", index, frame);
				if (((pin_first && frame == keys.begin()->first) || (pin_last && frame == keys.rbegin()->first)) && (point.x || point.y))
					return invalid(ApplyFailure::InvalidRepair, "repair endpoints must be fixed", index, frame);
			}
		}
	}
	if (!input.layouts.empty() && input.layouts.rbegin()->first >= targets.size())
		return invalid(ApplyFailure::InvalidRepair, "layout refers to a missing target", input.layouts.rbegin()->first);
	for (size_t index = 0; index < targets.size(); ++index) {
		auto *line = targets[index];
		if (!line || line->Comment)
			continue;
		auto const timing = ResolveLineTiming(*line, input);
		if (input.options.mode == ApplyMode::Compact && timing.end > timing.start) {
			int const first = std::max({0, input.direction_domain.first, timing.frames.first});
			int const last = std::min({input.video_frame_count - 1, input.direction_domain.last, timing.frames.last});
			for (int frame = first; frame < last; ++frame) {
				if (input.timecodes.TimeAtFrame(frame + 1) <= input.timecodes.TimeAtFrame(frame)) {
					return invalid(ApplyFailure::Clock, "Compact requires strictly increasing frame times in the applied range", index, frame + 1);
				}
			}
		}
		bool const geometry = NeedsGeometryApply(*line, input.model) || RequiresShapeEdit(input, index);
		if ((geometry || input.model == TrackModel::Similarity) && !definitions) {
			definitions.emplace(const_cast<AssFile&>(file));
		}
		MotionTrackApplyPlan part;
		ass::Snapshot animation_source;
		try {
			part = BuildLinePlan(file, line, input, timing, index, geometry, definitions ? &*definitions : nullptr, animation_source);
		}
		catch (std::invalid_argument const& error) {
			part = invalid(ApplyFailure::SourceGeometry, error.what());
		}
		result.held.insert(result.held.end(), part.held.begin(), part.held.end());
		if (part.diagnostic.reason != ApplyFailure::None) part.diagnostic.line = index;
		if (part.status == ApplyPlanStatus::IncompleteCoverage) {
			if (result.uncovered.empty()) result.diagnostic = part.diagnostic;
			result.uncovered.insert(result.uncovered.end(), part.uncovered.begin(), part.uncovered.end());
			continue;
		}
		if (part.status != ApplyPlanStatus::Ok) {
			part.held.clear();
			return part;
		}
		if (result.diagnostic.reason == ApplyFailure::None && part.diagnostic.reason != ApplyFailure::None) {
			result.diagnostic = part.diagnostic;
			result.publication_error = std::move(part.publication_error);
		}
		for (auto& planned : part.lines) {
			if (input.options.apply_defocus && (input.model == TrackModel::Translation || input.model == TrackModel::Similarity)) {
				auto reason = ApplyFailure::Defocus;
				try {
					if (ApplyDefocus(file, input, planned, animation_source) && input.options.split_defocus) {
						reason = ApplyFailure::DefocusLayers;
						SplitDefocus(file, planned, animation_source);
					}
				}
				catch (std::invalid_argument const& error) {
					return invalid(reason, error.what(), index);
				}
			}
			for (auto const& output : planned.parts)
				if (output.covered) result.event_count += output.fill_text ? 2 : 1;
			result.lines.push_back(std::move(planned));
		}
	}
	if (!result.uncovered.empty()) {
		result.status = ApplyPlanStatus::IncompleteCoverage;
		result.message = "trajectory does not cover every target line's apply domain";
		result.lines.clear();
		result.event_count = 0;
	}
	else if (result.event_count > 100)
		result.status = ApplyPlanStatus::NeedsConfirmation;
	return result;
}

} // namespace aegisub::motion_track
