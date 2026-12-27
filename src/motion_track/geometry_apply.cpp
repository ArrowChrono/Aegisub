#include "geometry_apply.h"

#include "compact_geometry.h"
#include "geometry_tags.h"
#include "session.h"
#include "../ass/document_edit.h"
#include "../ass/workspace.h"
#include "../ass_time_projection.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../perspective_ass_bounds.h"
#include "../perspective_ass_state.h"
#include "../perspective_apply_plan.h"
#include <libaegisub/ass/time.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace aegisub::motion_track {
namespace {
using namespace perspective;

MotionTrackApplyPlan Failure(ApplyDiagnostic diagnostic, std::string message) {
	MotionTrackApplyPlan result;
	result.diagnostic = diagnostic;
	result.status = ApplyPlanStatus::InvalidInput;
	result.message = std::move(message);
	return result;
}

std::optional<Matrix3> ScriptTransform(TrackSample const& sample, ApplyPlanInput const& input, size_t index) {
	double const sx = static_cast<double>(input.script_width) / input.storage_width;
	double const sy = static_cast<double>(input.script_height) / input.storage_height;
	RoiRideAnchor const origin{.valid = true, .center_x = input.origin_center_x, .center_y = input.origin_center_y};
	auto const storage = RelativeStorageTransform(sample, origin, input.model);
	if (!storage) return std::nullopt;
	Matrix3 const from_script({1 / sx, 0, 0, 0, 1 / sy, 0, 0, 0, 1});
	Matrix3 const to_script({sx, 0, 0, 0, sy, 0, 0, 0, 1});
	Matrix3 transform(storage->matrix);
	if (auto layout = input.layouts.find(index); layout != input.layouts.end())
		transform = transform * Matrix3(layout->second.matrix);
	return to_script * transform * from_script;
}

struct GeometryFrame {
	int frame = -1;
	int time = 0;
	bool held = false;
	Quad target;
	Quad vsfilter_target;
	Quad projected;
	EvaluatedTransformState state;
	std::string text;
	// Only the first frame of an accepted Compact span carries its proof.
	size_t checked_frames = 0;
	int checked_start = 0;
	int checked_end = 0;
};

constexpr auto pose_channels = std::array{
	&EvaluatedTransformState::scale_x, &EvaluatedTransformState::scale_y,
	&EvaluatedTransformState::shear_x, &EvaluatedTransformState::shear_y,
	&EvaluatedTransformState::rotation_x, &EvaluatedTransformState::rotation_y,
	&EvaluatedTransformState::rotation_z};
constexpr auto pose_names = std::array{"\\fscx", "\\fscy", "\\fax", "\\fay", "\\frx", "\\fry", "\\frz"};

bool SameOrigin(EvaluatedTransformState const& a, EvaluatedTransformState const& b) {
	return a.origin.has_value() == b.origin.has_value() &&
		   (!a.origin || (a.origin->x == b.origin->x && a.origin->y == b.origin->y));
}

// Start with motion alone, then allow in-plane rotation and uniform zoom,
// independent scales and shear, and finally changes to the plane itself.
// Retain the first pose's fixed origin and any constant source channels.
std::array<EvaluatedTransformState, 4> SpanEndpoints(
	EvaluatedTransformState const& first, EvaluatedTransformState const& last) {
	auto motion = first;
	motion.position = last.position;
	auto similarity = motion;
	similarity.rotation_z = last.rotation_z;
	if (last.scale_x * first.scale_y == last.scale_y * first.scale_x) {
		similarity.scale_x = last.scale_x;
		similarity.scale_y = last.scale_y;
	}
	auto affine = last;
	affine.rotation_x = first.rotation_x;
	affine.rotation_y = first.rotation_y;
	return {motion, similarity, affine, last};
}

ass::EventSnapshot ProjectionEvent(ass::EventCapture& definitions, AssDialogue const& line,
	ass::Snapshot const& tree, ass::Target target, ApplyPlanInput const& input) {
	auto event = definitions.Capture(line, tree, target);
	auto const [start, end] = GetAssDialogueTimesForOutput(line.Start, line.End, AssTimeOutputMode::LegacyRounding);
	event.start = start;
	event.context.duration_ms = end - start;
	event.context.play_width = input.script_width;
	event.context.play_height = input.script_height;
	event.context.storage_width = input.storage_width;
	event.context.storage_height = input.storage_height;
	event.context.project_position = true;
	return event;
}

// Even the full pose can miss an interior sample after VSFilter truncates
// the interpolated position. Verify the serialized span before accepting it.
double OutputBudget(ApplyPlanInput const& input) {
	return input.options.mode == ApplyMode::Exact ? 0.05 : input.options.compact_epsilon;
}

ApplyDiagnostic ProjectionFailure(ass::EventCapture& definitions, AssDialogue const& candidate,
								  std::span<GeometryFrame const> frames, ForwardInput const& source,
								  OutputCoordinateMapping mapping, ApplyPlanInput const& input) {
	auto const tree = ass::ParseDialogueText(candidate.Text.get());
	ForwardInput check = source;
	for (auto target : {ass::Target::Libass, ass::Target::VSFilter}) {
		auto const event = ProjectionEvent(definitions, candidate, tree, target, input);
		std::optional<ass::BoundDialogue> bound;
		if (frames.size() > 1) {
			bound.emplace(event.tree, target);
		}
		double const budget = OutputBudget(input);
		for (auto const& frame : frames) {
			auto const pose = ReadLanguageTransform(event, frame.time, bound ? &*bound : nullptr);
			if (pose) {
				check.state = *pose;
				auto const measured = MeasurePerspectiveResidual(check, target == ass::Target::VSFilter ? frame.vsfilter_target : frame.target, mapping);
				if (measured && measured.max_error <= budget) continue;
				if (measured)
					return {.reason = ApplyFailure::Budget, .frame = frame.frame, .target = target, .error = measured.max_error, .budget = budget};
				return {.reason = ApplyFailure::Readback, .frame = frame.frame, .target = target, .detail = measured.error};
			}
			return {.reason = ApplyFailure::Readback, .frame = frame.frame, .target = target};
		}
	}
	return {};
}

// Pose knots can change shape but share one move across the entire event.
// Judge that move on both renderer grids when choosing where to split a ramp.
double RampError(std::span<GeometryFrame const> frames, size_t index, PoseValues const& values,
	ForwardInput const& source, OutputCoordinateMapping mapping) {
	auto const& first = frames.front();
	auto const& last = frames.back();
	auto const& frame = frames[index];
	double const u = static_cast<double>(frame.time - first.time) / (last.time - first.time);
	auto const a = first.state.position;
	auto const b = last.state.position;
	auto pose = first.state;
	pose.position = {.x = std::lerp(a.x, b.x, u), .y = std::lerp(a.y, b.y, u)};
	for (size_t c = 0; c < pose_channels.size(); ++c) {
		pose.*pose_channels[c] = values[c];
	}
	auto check = source;
	auto error = [&](Quad const& target) {
		check.state = pose;
		auto const measured = MeasurePerspectiveResidual(check, target, mapping);
		return measured ? measured.max_error : std::numeric_limits<double>::infinity();
	};
	double const libass = error(frame.target);
	auto const grid = ass::SampleVSFilterPosition({.x = a.x, .y = a.y, .source = 0},
		{.x = b.x, .y = b.y, .source = 0}, u, mapping.scale_x, mapping.scale_y);
	pose.position = {.x = grid.x, .y = grid.y};
	return std::max(libass, error(frame.vsfilter_target));
}

PoseSample SamplePose(EvaluatedTransformState const& state, PoseSample const *previous, int time) {
	PoseSample point{.time = time};
	for (size_t i = 0; i < pose_channels.size(); ++i) {
		double value = state.*pose_channels[i];
		if (previous != nullptr && i >= 4) {
			value = previous->values[i] + std::remainder(value - previous->values[i], 360.0);
		}
		point.values[i] = point.written[i] = value;
	}
	return point;
}

// Generate the actual ASS interpolation before checking its geometry. This
// includes decimal rounding and event-relative time windows in the error test.
std::string AnimatedText(std::span<GeometryFrame const> frames, EvaluatedTransformState const& end_pose,
	int event_start, int position_decimals, PoseError const& projected_error) {
	auto const& first = frames.front();
	int const last_time = frames.back().time;
	int const t0 = std::max(0, first.time - event_start);
	int const t1 = std::max(t0 + 1, last_time - event_start);
	std::string position;
	if (first.state.position.x != end_pose.position.x || first.state.position.y != end_pose.position.y) {
		position = "\\move(" + FormatAssNumber(first.state.position.x, position_decimals) + "," +
			FormatAssNumber(first.state.position.y, position_decimals) + "," + FormatAssNumber(end_pose.position.x, position_decimals) + "," +
			FormatAssNumber(end_pose.position.y, position_decimals) + "," + std::to_string(t0) + "," + std::to_string(t1) + ")";
	}
	std::string animated;
	auto append = [&](auto const& from, auto const& to, int start, int end, double acceleration) {
		std::string tags;
		for (size_t i = 0; i < pose_names.size(); ++i) {
			if (to[i] != from[i]) {
				tags += std::string(pose_names[i]) + FormatAssNumber(to[i], 6);
			}
		}
		if (tags.empty()) {
			return;
		}
		animated += "\\t(" + std::to_string(start) + "," + std::to_string(end) + ",";
		if (acceleration != 1.0) {
			animated += FormatAssNumber(acceleration, 6) + ",";
		}
		animated += tags + ")";
	};
	if (projected_error) {
		std::vector<PoseSample> samples;
		samples.reserve(frames.size());
		for (auto const& frame : frames) {
			samples.push_back(SamplePose(frame.state, samples.empty() ? nullptr : &samples.back(), frame.time - event_start));
		}
		// Rounded intermediate tags can obscure a common power curve. Allow
		// one percent of each channel's excursion when proposing the exponent.
		// Only the projected error can authorize a ramp or the final event.
		PoseValues tolerances{};
		for (size_t c = 0; c < tolerances.size(); ++c) {
			auto const [lo, hi] = std::ranges::minmax_element(samples, {}, [c](auto const& point) { return point.values[c]; });
			tolerances[c] = (hi->values[c] - lo->values[c]) * 0.01;
		}
		for (auto const& piece : FitPosePieces(samples, tolerances, projected_error)) {
			auto const& a = samples[piece.i0];
			auto const& b = samples[piece.i1];
			append(a.written, b.written, a.time, b.time, piece.acceleration);
		}
	}
	else {
		auto const a = SamplePose(first.state, nullptr, t0);
		append(a.written, SamplePose(end_pose, &a, t1).written, t0, t1, 1.0);
	}
	if (position.empty() && animated.empty()) {
		return first.text;
	}
	auto const source = ass::BindPose(ass::ParseDialogueText(first.text), ass::field::Position | ass::PoseAxes);
	return ass::RewritePose(source, {.replace = position.empty() ? 0 : ass::field::Position, .animate = ass::PoseAxes,
		.line = position, .run = animated, .order = ass::PoseUpdate::Order::After}).text;
}

void FitCompactParts(AssFile const& file, ApplyPlanInput const& input, ass::EventCapture& definitions,
					 ForwardInput const& source, OutputCoordinateMapping mapping, EffectiveAssState const& original,
					 RepairKeys const *repair, PlannedLine& planned, std::span<GeometryFrame> frames, auto const& within_budget) {
	auto const *line = planned.source;
	auto& parts = planned.parts;
	double const output_error = OutputBudget(input);
	struct Span {
		size_t first, last;
	};
	std::vector<Span> pending;
	for (size_t i = parts.size(); i > 0;) {
		size_t const last = --i;
		while (i > 0 && parts[last].covered && parts[i - 1].covered &&
			   frames[i - 1].held == frames[last].held &&
			   (!repair || !repair->contains(input.timecodes.FrameAtTime(parts[i].start_ms, agi::vfr::START))))
			--i;
		pending.push_back({.first = i, .last = last});
	}
	std::vector<PlannedLinePart> compact;
	std::vector<Quad> candidate_outlines;
	while (!pending.empty()) {
		auto const span = pending.back();
		pending.pop_back();
		auto part = parts[span.first];
		if (span.first == span.last || !part.covered) {
			compact.push_back(std::move(part));
			continue;
		}
		part.end_ms = parts[span.last].end_ms;
		bool origins_match = true;
		for (size_t i = span.first + 1; i <= span.last; ++i)
			origins_match = origins_match && SameOrigin(frames[span.first].state, frames[i].state);
		auto const& first = frames[span.first];
		auto const& last = frames[span.last];
		auto const endpoints = SpanEndpoints(first.state, last.state);
		size_t worst = (span.first + span.last) / 2;
		bool accepted = false;
		auto const segment = std::span(frames).subspan(span.first, span.last - span.first + 1);
		for (size_t n = 0; origins_match && n <= endpoints.size(); ++n) {
			bool const ramps = n == endpoints.size();
			auto const& end = ramps ? last.state : endpoints[n];
			bool const full = n + 1 >= endpoints.size();
			if (!full) {
				if (std::ranges::all_of(pose_channels, [&](auto field) { return end.*field == endpoints[n + 1].*field; }))
					continue;
				// A cheap endpoint rejection cannot authorize a span. The full
				// candidate always runs to find the worst frame for splitting.
				auto const projected = ForwardQuad(source, end);
				if (!projected || !std::ranges::equal(projected.quad, last.target, within_budget))
					continue;
			}
			PoseError projected_error;
			if (ramps) {
				// More pose knots cannot bend the single move between anchors.
				if (segment.size() < 3 || !std::ranges::all_of(segment, [&](auto const& frame) {
						double const u = static_cast<double>(frame.time - first.time) / (last.time - first.time);
						return within_budget(first.state.position * (1 - u) + last.state.position * u, frame.state.position);
					})) {
					break;
				}
				projected_error = [&](size_t i, PoseValues const& values) {
					return RampError(segment, i, values, source, mapping) / output_error;
				};
			}
			auto text = AnimatedText(segment, end, static_cast<int>(agi::Time(part.start_ms)), input.options.position_decimals, projected_error);
			if (ramps && text == part.text) {
				break;
			}
			part.text = std::move(text);
			auto const candidate = ass::StageDialogue(*line, part.text, std::pair{part.start_ms, part.end_ms});
			PerspectiveEvent const prepared(file, candidate, source.play_resolution);
			double worst_error = 0.0;
			candidate_outlines.clear();
			for (size_t i = span.first; i <= span.last; ++i) {
				auto const state = prepared.At(frames[i].time);
				double error = output_error + 1.0;
				if (state && CheckAssPoseBounds(source.bounds, original, state.value) == AssBoundsError::None) {
					ForwardInput check = source;
					check.state = state.value.transform;
					auto const measured = MeasurePerspectiveResidual(check, frames[i].target, mapping);
					if (measured) {
						error = measured.max_error;
						candidate_outlines.push_back(measured.projected);
					}
				}
				if (error > worst_error) {
					worst_error = error;
					if (!ramps) {
						worst = i;
					}
				}
				if (!full && error > output_error) break;
			}
			auto const count = span.last - span.first + 1;
			if (worst_error > output_error || candidate_outlines.size() != count) continue;
			if (ProjectionFailure(definitions, candidate, segment, source, mapping, input).reason != ApplyFailure::None) {
				// Preview errors do not localize a renderer-specific failure.
				// Bisect to keep repeated checks bounded on long spans.
				worst = (span.first + span.last) / 2;
				continue;
			}
			// A consumed span will never seed another fit. Retain its exact
			// serialized text and clock for the final coverage pass.
			segment.front().text = part.text;
			segment.front().checked_frames = count;
			segment.front().checked_start = candidate.Start.GetMillisecond();
			segment.front().checked_end = candidate.End.GetMillisecond();
			accepted = true;
			break;
		}
		if (accepted) {
			for (size_t i = span.first; i <= span.last; ++i)
				frames[i].projected = candidate_outlines[i - span.first];
			part.x1 = last.state.position.x;
			part.y1 = last.state.position.y;
			compact.push_back(std::move(part));
		}
		else {
			worst = std::clamp(worst, span.first, span.last - 1);
			pending.push_back({.first = worst + 1, .last = span.last});
			pending.push_back({.first = span.first, .last = worst});
		}
	}
	parts = std::move(compact);
}

void VerifyMergedParts(MotionTrackApplyPlan& result, ApplyPlanInput const& input, ass::EventCapture& definitions,
					   ForwardInput const& source, OutputCoordinateMapping mapping, std::vector<GeometryFrame>& frames) {
	auto const *line = result.lines.front().source;
	auto const& parts = result.lines.front().parts;
	// Use the serialized clock after all splits and merges, including static
	// singletons which never entered the span fitter.
	std::erase_if(frames, [](auto const& frame) { return frame.frame < 0; });
	auto remaining = std::span<GeometryFrame const>(frames);
	for (auto const& part : parts) {
		if (!part.covered) {
			continue;
		}
		auto const candidate = ass::StageDialogue(*line, part.text, std::pair{part.start_ms, part.end_ms});
		int const first = std::max(0, input.timecodes.FrameAtTime(candidate.Start.GetMillisecond(), agi::vfr::START));
		int const last = std::min(input.video_frame_count - 1, input.timecodes.FrameAtTime(candidate.End.GetMillisecond(), agi::vfr::END));
		if (first > last) {
			result.diagnostic = {.reason = ApplyFailure::CoverageMismatch, .frame = first};
			result.publication_error = "libass/VSFilter at frame " + std::to_string(first) +
									   ": serialized event covers no video frames";
			break;
		}
		size_t count = 0;
		for (int frame = first; frame <= last; ++frame) {
			if (count == remaining.size() || remaining[count].frame != frame) {
				result.diagnostic = {.reason = ApplyFailure::CoverageMismatch, .frame = frame};
				result.publication_error = "libass/VSFilter at frame " + std::to_string(frame) +
										   ": serialized coverage differs from the tracked interval";
				break;
			}
			++count;
		}
		if (result.diagnostic.reason != ApplyFailure::None) {
			break;
		}
		auto const& checked = remaining.front();
		if (checked.checked_frames != count || checked.checked_start != candidate.Start.GetMillisecond() ||
			checked.checked_end != candidate.End.GetMillisecond() || checked.text != part.text) {
			result.diagnostic = ProjectionFailure(definitions, candidate, remaining.first(count), source, mapping, input);
			if (result.diagnostic.reason != ApplyFailure::None) {
				auto const& failure = result.diagnostic;
				result.publication_error = std::string(failure.target == ass::Target::VSFilter ? "VSFilter" : "libass") +
										   " at frame " + std::to_string(failure.frame) + (failure.reason == ApplyFailure::Budget ? ": geometry exceeds the pixel error budget" : ": unresolved geometry");
				break;
			}
		}
		remaining = remaining.subspan(count);
	}
	if (result.diagnostic.reason == ApplyFailure::None && !remaining.empty()) {
		result.diagnostic = {.reason = ApplyFailure::CoverageMismatch, .frame = remaining.front().frame};
		result.publication_error = "libass/VSFilter at frame " + std::to_string(remaining.front().frame) +
								   ": serialized output omits tracked frames";
	}
}

} // namespace

AssDialogue StageSeedPosition(AssFile const& file, AssDialogue const& line, ApplyPlanInput const& input) {
	double x = 0, y = 0;
	ResolveDialogueOrigin(file, line, input.seed_time_ms, input.script_width, input.script_height, x, y);
	return ass::StageDialogue(line, ass::RewritePlacement(line.Text.get(), "\\pos" + FormatAssPoint({.x = x, .y = y}, 6)));
}

bool NeedsGeometryApply(AssDialogue const& line, TrackModel model) {
	if (model == TrackModel::Affine || model == TrackModel::Homography)
		return true;
	return InspectGeometryTags(line.Text.get()).requires_geometry;
}

Quad RepairOffset(RepairKeys const& keys, int frame, agi::vfr::Framerate const& timecodes) {
	auto const right = keys.lower_bound(frame);
	if (right == keys.end()) return {};
	if (right->first == frame) return right->second;
	if (right == keys.begin()) return {};
	auto const left = std::prev(right);
	double const start = timecodes.TimeAtFrame(left->first);
	double const end = timecodes.TimeAtFrame(right->first);
	double const t = (timecodes.TimeAtFrame(frame) - start) / (end - start);
	Quad delta;
	for (size_t i = 0; i < delta.size(); ++i)
		delta[i] = left->second[i] * (1 - t) + right->second[i] * t;
	return delta;
}

MotionTrackApplyPlan FinishGeometryPlan(AssFile const& file, ApplyPlanInput const& input, size_t index,
	std::span<ResolvedPoint const> points, perspective::Vec2 seed_anchor, ass::Snapshot const& authored_placement,
	ass::EventCapture& definitions, MotionTrackApplyPlan result) {
	if (input.options.mode == ApplyMode::Compact && input.options.compact_epsilon <= 0)
		return Failure({.reason = ApplyFailure::InvalidInput}, "full geometry Compact requires a positive pixel error budget");
	bool const similarity = input.model == TrackModel::Similarity;
	if (input.model != TrackModel::Translation && input.options.smooth_frames > 0)
		return Failure({.reason = ApplyFailure::Unsupported}, "smoothing requires translation tracking");
	if (input.model != TrackModel::Translation && !similarity && input.options.stabilization.enable)
		return Failure({.reason = ApplyFailure::Unsupported}, "stabilization requires translation or similarity tracking");
	if ((!similarity || input.options.mode != ApplyMode::Exact) &&
		(input.options.scale_border || input.options.scale_shadow || input.options.scale_blur))
		return Failure({.reason = ApplyFailure::Unsupported}, "border/shadow/blur scaling requires Exact similarity tracking");
	auto const *line = result.lines.front().source;
	auto const seed_position = "\\pos" + FormatAssPoint(seed_anchor, 6);
	auto const frozen = StageSeedPosition(file, *line, input);
	// Selected lines can start after or end before the common tracking seed.
	// Geometry is static here; only the position anchor uses the original seed.
	int const capture_time = std::clamp(input.seed_time_ms,
										line->Start.GetMillisecond(), line->End.GetMillisecond() - 1);
	auto const evaluated = PerspectiveEvent(file, frozen, {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)}).At(capture_time);
	if (!evaluated.CanApply()) {
		auto rejected = evaluated ? Failure({.reason = ApplyFailure::Perspective, .detail = evaluated.apply_blocker}, DescribeAssApplyBlocker(evaluated.apply_blocker))
								  : Failure({.reason = ApplyFailure::Perspective, .detail = evaluated.error}, DescribeAssStateError(evaluated.error));
		if (evaluated.geometry_issue) {
			// Staging can move or resize the position tag. Only publish offsets in the original event.
			rejected.geometry_issue = frozen.Text.get() == line->Text.get()
				? evaluated.geometry_issue : BindPerspectivePose(line->Text.get()).issue;
			if (rejected.geometry_issue) rejected.message = rejected.geometry_issue->Describe();
		}
		return rejected;
	}
	ForwardInput source;
	source.play_resolution = {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)};
	source.video_storage_resolution = Resolution{.width = static_cast<double>(input.storage_width), .height = static_cast<double>(input.storage_height)};
	int const layout_x = file.GetScriptInfoAsInt("LayoutResX");
	int const layout_y = file.GetScriptInfoAsInt("LayoutResY");
	if (layout_x > 0 && layout_y > 0)
		source.layout_resolution = Resolution{.width = static_cast<double>(layout_x), .height = static_cast<double>(layout_y)};
	auto const layout_aspect = ResolvePerspectiveLayoutAspect(source);
	if (!layout_aspect)
		return Failure({.reason = ApplyFailure::InvalidInput}, "invalid script-to-layout coordinate mapping");
	auto const bounds = EvaluateAssBaseBounds({.line = &frozen, .state = &evaluated.value, .text_extents = input.text_extents, .layout_aspect = *layout_aspect});
	if (!bounds)
		return Failure({.reason = ApplyFailure::Perspective, .detail = bounds.error}, DescribeAssBoundsError(bounds.error));
	source.bounds = bounds.value;
	source.state = evaluated.value.transform;
	source.state.position = seed_anchor;
	auto const base = ForwardQuad(source);
	if (!base)
		return Failure({.reason = ApplyFailure::Perspective, .detail = base.error}, DescribeForwardError(base.error));
	OutputCoordinateMapping const mapping{.scale_x = static_cast<double>(input.storage_width) / input.script_width,
										  .scale_y = static_cast<double>(input.storage_height) / input.script_height};
	// VSFilter truncates the original endpoints before interpolation. Sampling
	// the frozen position would also round authored coordinates to six decimals.
	auto grid_pose = source.state;
	if (authored_placement) {
		auto const event = ProjectionEvent(definitions, *line, authored_placement, ass::Target::VSFilter, input);
		auto const sampled = event.At(input.seed_time_ms, ass::EvaluateMode::ValuesOnly);
		if (!sampled.position) {
			return Failure({.reason = ApplyFailure::Position, .target = ass::Target::VSFilter}, "VSFilter could not resolve the original seed position");
		}
		grid_pose.position = {.x = sampled.position->x, .y = sampled.position->y};
	}
	else {
		ass::Anchor const anchor{.x = seed_anchor.x, .y = seed_anchor.y, .source = 0};
		auto const grid = ass::SampleVSFilterPosition(anchor, anchor, 0., mapping.scale_x, mapping.scale_y);
		grid_pose.position = {.x = grid.x, .y = grid.y};
	}
	auto const grid_position = grid_pose.position;
	auto const grid_base = ForwardQuad(source, grid_pose);
	if (!grid_base) {
		return Failure({.reason = ApplyFailure::Perspective, .detail = grid_base.error}, DescribeForwardError(grid_base.error));
	}
	bool const clip = InspectGeometryTags(line->Text.get()).has_clip;
	std::vector<GeometryFrame> frames;
	auto& parts = result.lines.front().parts;
	auto& outlines = result.lines.front().outlines;
	outlines.reserve(points.size());
	frames.reserve(parts.size());
	PerspectiveTagRewriter cost_writer(frozen.Text.get(), evaluated.value.transform,
											 evaluated.value.event_style_transform);
	double const position_factor = std::pow(10.0, input.options.position_decimals);
	double const output_error = OutputBudget(input);
	// Composing the script transform can round a corner differently from
	// applying the storage matrix about its anchor. Avoid spending the last
	// few bits on optional simplifications. Final readback uses the full budget.
	auto const within_budget = [&](Vec2 a, Vec2 b) {
		double const magnitude = std::max({std::abs(b.x) * mapping.scale_x, std::abs(b.y) * mapping.scale_y,
			std::abs(input.origin_center_x), std::abs(input.origin_center_y)});
		double const roundoff = 8 * std::numeric_limits<double>::epsilon() * magnitude;
		return std::hypot((a.x - b.x) * mapping.scale_x, (a.y - b.y) * mapping.scale_y) + roundoff <= output_error;
	};
	auto const repair = input.repairs.find(index);
	std::optional<EvaluatedTransformState> seed;
	size_t next = 0;
	for (auto& part : parts) {
		if (!part.covered) {
			frames.emplace_back();
			continue;
		}
		auto const& resolved = points[next++];
		int const frame = resolved.frame;
		bool const held = resolved.held;
		auto sample = *resolved.sample;
		if (input.options.smooth_frames > 0 || input.options.stabilization.enable) {
			sample.center_x = resolved.x * mapping.scale_x;
			sample.center_y = resolved.y * mapping.scale_y;
		}
		if (similarity && (input.options.stabilization.enable || input.options.channels != SimilarityChannels{})) {
			double const angle = -resolved.rot_deg * std::numbers::pi / 180.0;
			double const scale = resolved.growth_x;
			double const a = scale * std::cos(angle), b = scale * std::sin(angle);
			sample.transform.matrix = {a, -b, 0, b, a, 0, 0, 0, 1};
		}
		auto const mapped = ScriptTransform(sample, input, index);
		if (!mapped) return Failure({.reason = ApplyFailure::Projection, .frame = frame}, "invalid motion projection");
		auto matrix = *mapped;
		Homography const transform(matrix);
		Quad target;
		for (size_t i = 0; i < target.size(); ++i) {
			auto const point = transform.Map(base.quad[i]);
			if (!point)
				return Failure({.reason = ApplyFailure::Projection, .frame = frame}, "tracked geometry crosses the perspective projection plane");
			target[i] = *point;
		}
		if (repair != input.repairs.end() && frame >= repair->second.begin()->first && frame <= repair->second.rbegin()->first) {
			auto const delta = RepairOffset(repair->second, frame, input.timecodes);
			auto pose = RelativeStorageTransform(sample, {.valid = true, .center_x = input.origin_center_x,
				.center_y = input.origin_center_y}, input.model);
			if (!pose) return Failure({.reason = ApplyFailure::InvalidRepair, .frame = frame}, "invalid repair pose");
			Homography const h(Matrix3(pose->matrix));
			auto inverse = h.Inverse();
			if (!inverse) return Failure({.reason = ApplyFailure::InvalidRepair, .frame = frame}, "singular repair pose");
			for (size_t i = 0; i < target.size(); ++i) {
				auto point = inverse->Map({.x = target[i].x * mapping.scale_x, .y = target[i].y * mapping.scale_y});
				if (!point) return Failure({.reason = ApplyFailure::InvalidRepair, .frame = frame}, "invalid repair reference");
				auto mapped_point = h.Map(*point + delta[i]);
				if (!mapped_point) return Failure({.reason = ApplyFailure::InvalidRepair, .frame = frame}, "invalid repaired corner");
				target[i] = {.x = mapped_point->x / mapping.scale_x, .y = mapped_point->y / mapping.scale_y};
			}
			Rect const unit{.left = 0, .top = 0, .right = 1, .bottom = 1};
			auto const before = MakeHomography(unit, base.quad);
			auto const after = MakeHomography(unit, target);
			if (!before || !after) return Failure({.reason = ApplyFailure::InvalidRepair, .frame = frame}, "repair requires a convex outline");
			auto const from_base = before.value.Matrix().Inverse();
			if (!from_base) return Failure({.reason = ApplyFailure::Projection, .frame = frame}, "singular source outline");
			matrix = after.value.Matrix() * *from_base;
		}
		auto grid_target = target;
		if (grid_position.x != seed_anchor.x || grid_position.y != seed_anchor.y) {
			Homography const adjusted(matrix);
			for (size_t i = 0; i < grid_target.size(); ++i) {
				auto const point = adjusted.Map(grid_base.quad[i]);
				if (!point) {
					return Failure({.reason = ApplyFailure::Projection, .frame = frame, .target = ass::Target::VSFilter}, "VSFilter source crosses the perspective projection plane");
				}
				grid_target[i] = *point;
			}
		}
		auto const positioned = ass::RewritePlacement(std::move(part.text), seed_position);
		SolverInput solve;
		solve.source = source;
		if (input.options.scale_border || input.options.scale_shadow) {
			// Quantization must cover the same rounded outline and shadow as the
			// final readback. They expand residual samples, not the seed quad.
			auto const event = ass::StageDialogue(*line, positioned, std::pair{part.start_ms, part.end_ms});
			auto const effects = PerspectiveEvent(file, event, source.play_resolution).At(input.timecodes.TimeAtFrame(frame));
			if (!effects) return Failure({.reason = ApplyFailure::Perspective, .frame = frame, .detail = effects.error}, DescribeAssStateError(effects.error));
			auto const& pose = effects.value.transform;
			solve.source.state.outline_x = pose.outline_x;
			solve.source.state.outline_y = pose.outline_y;
			solve.source.state.shadow_x = pose.shadow_x;
			solve.source.state.shadow_y = pose.shadow_y;
		}
		solve.target = target;
		solve.output_mapping = mapping;
		solve.event_style = evaluated.value.event_style_transform;
		solve.locked_rotation_z = PerspectiveRotationLock(evaluated.value);
		solve.max_error = input.options.mode == ApplyMode::Exact
							  ? 0.05
							  : std::min(0.05, input.options.compact_epsilon * 0.25);
		// Shape simplification and serialization share one output budget.
		if (repair != input.repairs.end()) solve.max_error *= 0.5;
		solve.shape_tolerance = solve.max_error;
		auto const written_position = [&](Vec2 pos) {
			return Vec2{.x = std::round(pos.x * position_factor) / position_factor,
				.y = std::round(pos.y * position_factor) / position_factor};
		};
		if (input.options.mode == ApplyMode::Exact) {
			solve.position_decimals = input.options.position_decimals;
		}
		solve.fits_output = [&](EvaluatedTransformState state) {
			auto const pos = written_position(state.position);
			state.position = pos;
			// Compare the direct corners too. Reconstructing a homography for
			// residual samples can lose the last bit at the budget boundary.
			auto const direct = ForwardQuad(solve.source, state);
			if (!direct || !std::ranges::equal(direct.quad, target, within_budget)) {
				return false;
			}
			ass::Anchor const anchor{.x = pos.x, .y = pos.y, .source = 0};
			auto const grid = ass::SampleVSFilterPosition(anchor, anchor, 0., mapping.scale_x, mapping.scale_y);
			if (grid.x == pos.x && grid.y == pos.y && grid_position.x == source.state.position.x && grid_position.y == source.state.position.y) {
				return true;
			}
			auto projected = solve.source;
			projected.state = state;
			projected.state.position = {.x = grid.x, .y = grid.y};
			auto const measured = MeasurePerspectiveResidual(projected, grid_target, mapping);
			return measured && measured.max_error <= (input.options.mode == ApplyMode::Exact ? solve.max_error : output_error) &&
				std::ranges::equal(measured.projected, grid_target, within_budget);
		};
		// Check position precision during candidate selection and compression,
		// so an economical pose cannot crowd out another pose that survives
		// the final position rounding within the user's geometry error budget.
		solve.measure_tag_cost = [&](EvaluatedTransformState const& state,
									 SerializedTransformState const& serialized, PerspectiveScalePolicy scale_policy)
			-> std::optional<PerspectiveTagCost> {
			ForwardInput quantized = solve.source;
			quantized.state = state;
			quantized.state.position = written_position(state.position);
			auto const residual = MeasurePerspectiveResidual(quantized, target, mapping);
			if (!residual || residual.max_error > (input.options.mode == ApplyMode::Exact ? solve.max_error : output_error)) {
				return std::nullopt;
			}
			auto actual = serialized;
			actual.position = FormatAssPoint(quantized.state.position, input.options.position_decimals);
			return cost_writer.MeasureCost(quantized.state, actual, scale_policy, PerspectiveRepresentationPolicy::Automatic);
		};
		// Re-solving a stationary target from its rounded output can oscillate
		// between equally valid tags. Keep the original seed throughout a hold.
		if (frames.empty() || frames.back().frame < 0 || frames.back().frame + 1 != frame ||
			(repair != input.repairs.end() && repair->second.contains(frame)))
			seed.reset();
		else if (!std::ranges::equal(frames.back().target, target, [](Vec2 a, Vec2 b) {
			return a.x == b.x && a.y == b.y;
		})) {
			if (held || frames.back().held) seed.reset();
			else seed = frames.back().state;
		}
		auto const solved = SolvePerspectiveTags(solve, seed ? &*seed : nullptr);
		if (!solved && solved.forward_error != ForwardError::None)
			return Failure({.reason = ApplyFailure::Perspective, .frame = frame, .detail = solved.forward_error}, std::string(DescribeForwardError(solved.forward_error)) + " at frame " + std::to_string(frame));
		if (!solved) {
			ApplyDiagnostic failure{.reason = ApplyFailure::Perspective, .frame = frame, .detail = solved.error};
			if (auto const& metrics = solved.no_feasible_metrics) {
				failure.reason = ApplyFailure::Budget;
				failure.error = metrics->best_error;
				failure.budget = metrics->budget;
			}
			return Failure(failure, std::string(DescribeSolverError(solved.error)) +
										"; increase Position decimals or Compact error if the output precision is insufficient");
		}
		if (solved.candidate->max_error > solve.max_error)
			return Failure({.reason = ApplyFailure::Budget, .frame = frame, .error = solved.candidate->max_error, .budget = solve.max_error}, "tracked geometry cannot be represented by ASS within the pixel error budget");
		// Keep the temporal planner's per-part fade tags, then compose all
		// absolute script geometry before replacing the glyph transform.
		auto const tags = TransformGeometryTags(positioned, matrix, solve.max_error / std::max(mapping.scale_x, mapping.scale_y));
		if (!tags.success)
			return Failure({.reason = ApplyFailure::Attachments, .frame = frame}, tags.error);
		if (tags.has_animated_clip)
			return Failure({.reason = ApplyFailure::AnimatedClip, .frame = frame}, "animated clips must be made static before applying motion tracking");
		// Retiming touches only color and opacity. Of the seed pose channels,
		// only the serialized origin can change during attachment projection.
		auto staged_pose = solve.source.state;
		if (staged_pose.origin) {
			auto const placement = ass::ReadSourcePlacement(tags.text);
			if (!placement.origin || placement.invalid_number || placement.invalid_arity)
				return Failure({.reason = ApplyFailure::Perspective, .frame = frame, .detail = AssStateError::InvalidGeometryParameter}, DescribeAssStateError(AssStateError::InvalidGeometryParameter));
			staged_pose.origin = Vec2{.x = placement.origin->x, .y = placement.origin->y};
		}
		auto const rewritten = RewritePerspectiveTags(tags.text, staged_pose,
													  evaluated.value.event_style_transform, *solved.candidate);
		if (!rewritten)
			return Failure({.reason = ApplyFailure::Perspective, .frame = frame, .detail = rewritten.error}, DescribeRewriteError(rewritten.error));
		// The solver chooses precision for the pose channels independently.
		// Apply the user's position precision only to the final output, so it
		// cannot alter the reference geometry or be bypassed by a no-op rewrite.
		auto const final_text = ass::RewritePlacement(rewritten.text,
			"\\pos" + FormatAssPoint(solved.candidate->state.position, input.options.position_decimals));
		auto const staged = ass::StageDialogue(*line, final_text, std::pair{part.start_ms, part.end_ms});
		auto const written_state = PerspectiveEvent(file, staged, source.play_resolution).At(input.timecodes.TimeAtFrame(frame));
		if (!written_state)
			return Failure({.reason = ApplyFailure::Perspective, .frame = frame, .detail = written_state.error}, DescribeAssStateError(written_state.error));
		// Only pose, attachments and timing changed. Keep the original metrics,
		// but check the actual serialized scale and layout on every frame.
		auto const error = CheckAssPoseBounds(source.bounds, evaluated.value, written_state.value);
		if (error != AssBoundsError::None) return Failure({.reason = ApplyFailure::Perspective, .frame = frame, .detail = error}, DescribeAssBoundsError(error));
		ForwardInput written = source;
		written.state = written_state.value.transform;
		auto const residual = MeasurePerspectiveResidual(written, target, mapping);
		if (!residual) {
			auto const reason = residual.forward_error != ForwardError::None
				? DescribeForwardError(residual.forward_error) : DescribeResidualError(residual.error);
			ApplyDiagnostic failure{.reason = ApplyFailure::Perspective, .frame = frame};
			if (residual.forward_error != ForwardError::None)
				failure.detail = residual.forward_error;
			else
				failure.detail = residual.error;
			return Failure(failure, std::string(reason) + " at frame " + std::to_string(frame));
		}
		if (residual.max_error > output_error)
			return Failure({.reason = ApplyFailure::Budget, .frame = frame, .error = residual.max_error, .budget = output_error}, "written ASS geometry exceeds the pixel error budget at frame " + std::to_string(frame) +
																																	  " (" + std::to_string(residual.max_error) + " px); increase Position decimals or Compact error");
		part.text = staged.Text.get();
		part.x0 = part.x1 = written_state.value.transform.position.x;
		part.y0 = part.y1 = written_state.value.transform.position.y;
		frames.push_back({.frame = frame, .time = input.timecodes.TimeAtFrame(frame), .held = held, .target = target, .vsfilter_target = grid_target,
			.projected = residual.projected, .state = written_state.value.transform, .text = part.text});
	}

	// Compact tests serialized ASS at every source frame. Projective tag
	// interpolation is nonlinear in screen space, so scalar-channel error
	// alone cannot certify a segment. Clip paths and origins have no general
	// ASS animation; those frames remain static and identical parts merge.
	if (input.options.mode == ApplyMode::Compact && !clip && !input.options.apply_fad)
		FitCompactParts(file, input, definitions, source, mapping, evaluated.value,
						repair == input.repairs.end() ? nullptr : &repair->second, result.lines.front(), frames, within_budget);
	for (auto const& frame : frames) {
		if (frame.frame >= 0) outlines.emplace_back(frame.frame, frame.projected);
	}
	std::vector<PlannedLinePart> merged;
	for (auto& part : parts) {
		if (!merged.empty() && part.covered && merged.back().covered &&
			merged.back().end_ms == part.start_ms && merged.back().text == part.text &&
			part.text.find("\\t(") == std::string::npos && part.text.find("\\move(") == std::string::npos &&
			part.text.find("\\fad") == std::string::npos) {
			merged.back().end_ms = part.end_ms;
		}
		else
			merged.push_back(std::move(part));
	}
	parts = std::move(merged);
	VerifyMergedParts(result, input, definitions, source, mapping, frames);
	result.status = ApplyPlanStatus::Ok;
	return result;
}

std::vector<ProjectedOutline> ProjectPlan(AssFile const& file, MotionTrackApplyPlan const& plan,
	ApplyPlanInput const& input) {
	std::vector<ProjectedOutline> result;
	if (!plan.has_mutations() || input.script_width <= 0 || input.script_height <= 0) return result;
	ForwardInput projection;
	projection.play_resolution = {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)};
	projection.video_storage_resolution = Resolution{.width = static_cast<double>(input.storage_width), .height = static_cast<double>(input.storage_height)};
	int const width = file.GetScriptInfoAsInt("LayoutResX"), height = file.GetScriptInfoAsInt("LayoutResY");
	if (width > 0 && height > 0) projection.layout_resolution = Resolution{.width = static_cast<double>(width), .height = static_cast<double>(height)};
	auto const aspect = ResolvePerspectiveLayoutAspect(projection);
	if (!aspect) return result;
	for (size_t index = 0; index < plan.lines.size(); ++index) {
		auto const& line = plan.lines[index];
		auto append = [&](int frame, Quad quad) {
			for (auto& point : quad) {
				point.x *= static_cast<double>(input.storage_width) / input.script_width;
				point.y *= static_cast<double>(input.storage_height) / input.script_height;
			}
			result.push_back({.line = index, .frame = frame, .quad = quad});
		};
		if (!line.outlines.empty()) {
			for (auto const& [frame, quad] : line.outlines) append(frame, quad);
			continue;
		}
		// Position-only plans leave glyph layout intact. Resolve it once on demand
		// so planning a translation never needs the host font service.
		auto const& event = *line.source;
		auto const source = PerspectiveEvent(file, event, projection.play_resolution).At(event.Start.GetMillisecond());
		if (!source) continue;
		if (line.measured_bounds) {
			if (!*line.measured_bounds) continue;
			projection.bounds = line.measured_bounds->value;
		}
		else {
			auto bounds = MeasureUnscaledAssBounds({.line = &event, .state = &source.value,
				.text_extents = input.text_extents, .layout_aspect = *aspect});
			if (!bounds) continue;
			projection.bounds = std::move(bounds.value);
		}
		auto state = source.value;
		for (auto const& part : line.parts) {
			if (!part.covered) continue;
			auto const [start, end] = GetAssDialogueTimesForOutput(part.start_ms, part.end_ms, AssTimeOutputMode::LegacyRounding);
			auto const placement = part.PreviewPlacement(input.options.position_decimals);
			size_t ramp = 1;
			int const first = std::max(0, input.timecodes.FrameAtTime(start, agi::vfr::START));
			for (int frame = first; frame < input.video_frame_count; ++frame) {
				int const time = input.timecodes.TimeAtFrame(frame);
				if (time >= end) break;
				if (time < start) continue;
				int const elapsed = time - start;
				auto const position = placement.At(elapsed, end - start);
				auto& pose = state.transform;
				pose.event_time_ms = elapsed;
				pose.position = {.x = position.x, .y = position.y};
				if (!part.poses.empty()) {
					while (ramp < part.poses.size() && part.poses[ramp].end_ms <= elapsed) ++ramp;
					auto values = part.poses[ramp - 1].values;
					if (ramp < part.poses.size()) {
						auto const& next = part.poses[ramp];
						auto const progress = ass::TransformProgress(elapsed, next.start_ms, next.end_ms, next.acceleration).value();
						constexpr std::array fields{ass::field::RotateZ, ass::field::ScaleX, ass::field::ScaleY};
						for (size_t c = 0; c < fields.size(); ++c)
							values[c] = ass::SampleNumericChannel(fields[c], values[c], next.values[c], progress);
					}
					pose.rotation_z = values[0];
					pose.scale_x = values[1];
					pose.scale_y = values[2];
				}
				if (CheckAssPoseBounds(projection.bounds, source.value, state) != AssBoundsError::None) continue;
				auto outline = ForwardQuad(projection, pose);
				if (!outline) continue;
				append(frame, outline.quad);
			}
		}
	}
	return result;
}

} // namespace aegisub::motion_track
