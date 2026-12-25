#include "geometry_apply.h"

#include "geometry_tags.h"
#include "session.h"
#include "../ass/document_edit.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../perspective_ass_bounds.h"
#include "../perspective_ass_state.h"
#include "../perspective_apply_plan.h"
#include <libaegisub/ass/time.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace aegisub::motion_track {
namespace {
using namespace perspective;

MotionTrackApplyPlan Failure(std::string message) {
	MotionTrackApplyPlan result;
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
	int time = 0;
	bool held = false;
	Quad target;
	EvaluatedTransformState state;
	std::string text;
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

// Generate the actual ASS interpolation before checking its geometry. This
// includes decimal rounding and event-relative time windows in the error test.
std::string AnimatedText(GeometryFrame const& first, GeometryFrame const& last,
						 int event_start, int position_decimals) {
	int const t0 = std::max(0, first.time - event_start);
	int const t1 = std::max(t0 + 1, last.time - event_start);
	std::string position;
	if (first.state.position.x != last.state.position.x || first.state.position.y != last.state.position.y) {
		position = "\\move(" + FormatAssNumber(first.state.position.x, position_decimals) + "," +
			FormatAssNumber(first.state.position.y, position_decimals) + "," + FormatAssNumber(last.state.position.x, position_decimals) + "," +
			FormatAssNumber(last.state.position.y, position_decimals) + "," + std::to_string(t0) + "," + std::to_string(t1) + ")";
	}
	std::string animated;
	for (size_t i = 0; i < pose_channels.size(); ++i) {
		auto const channel = pose_channels[i];
		double end = last.state.*channel;
		if (i >= 4)
			end = first.state.*channel + std::remainder(end - first.state.*channel, 360.0);
		if (end != first.state.*channel)
			animated += std::string(pose_names[i]) + FormatAssNumber(end, 6);
	}
	if (position.empty() && animated.empty()) return first.text;
	if (!animated.empty()) animated = "\\t(" + std::to_string(t0) + "," + std::to_string(t1) + "," + animated + ")";
	auto const source = ass::BindPose(ass::ParseDialogueText(first.text), ass::field::Position | ass::PoseAxes);
	return ass::RewritePose(source, {.replace = position.empty() ? 0 : ass::field::Position, .animate = ass::PoseAxes,
		.line = position, .run = animated, .order = ass::PoseUpdate::Order::After}).text;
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

MotionTrackApplyPlan BuildGeometryApplyPlan(AssFile const& file,
											AssDialogue *line, ApplyPlanInput const& input, size_t index) {
	if (input.options.mode == ApplyMode::Compact && input.options.compact_epsilon <= 0)
		return Failure("full geometry Compact requires a positive pixel error budget");
	if (input.options.smooth_frames > 0 || input.options.stabilization.enable ||
		input.options.scale_border || input.options.scale_shadow || input.options.scale_blur)
		return Failure("disable smoothing, stabilization and border/shadow/blur scaling before applying full geometry tracking");
	// The position planner owns temporal coverage and per-event fade slicing.
	// Its frame-parts mode deliberately keeps distinct poses even when their
	// centers coincide (pure shear, zoom and perspective can all do that).
	ApplyPlanInput temporal = input;
	temporal.model = TrackModel::Translation;
	temporal.options.mode = ApplyMode::Exact;
	temporal.options.smooth_frames = 0;
	temporal.options.stabilization.enable = false;
	auto result = BuildPositionApplyPlan(file, {line}, temporal, true);
	if (!result.has_mutations())
		return result;

	auto const frozen = StageSeedPosition(file, *line, input);
	// Selected lines can start after or end before the common tracking seed.
	// Geometry is static here; only the position anchor uses the original seed.
	int const capture_time = std::clamp(input.seed_time_ms,
										line->Start.GetMillisecond(), line->End.GetMillisecond() - 1);
	auto const evaluated = PerspectiveEvent(file, frozen, {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)}).At(capture_time);
	if (!evaluated.CanApply()) {
		auto rejected = Failure(evaluated ? DescribeAssApplyBlocker(evaluated.apply_blocker) : DescribeAssStateError(evaluated.error));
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
		return Failure("invalid script-to-layout coordinate mapping");
	auto const bounds = EvaluateAssBaseBounds({.line = &frozen, .state = &evaluated.value, .text_extents = input.text_extents, .layout_aspect = *layout_aspect});
	if (!bounds)
		return Failure(DescribeAssBoundsError(bounds.error));
	source.bounds = bounds.value;
	source.state = evaluated.value.transform;
	auto const seed_position = "\\pos" + FormatAssPoint(source.state.position, 6);
	auto const base = ForwardQuad(source);
	if (!base)
		return Failure(DescribeForwardError(base.error));
	OutputCoordinateMapping const mapping{.scale_x = static_cast<double>(input.storage_width) / input.script_width,
										  .scale_y = static_cast<double>(input.storage_height) / input.script_height};
	bool const clip = InspectGeometryTags(line->Text.get()).has_clip;
	std::vector<GeometryFrame> frames;
	auto& parts = result.lines.front().parts;
	frames.reserve(parts.size());
	PerspectiveTagRewriter const cost_writer(frozen.Text.get(), evaluated.value.transform,
											 evaluated.value.event_style_transform);
	double const position_factor = std::pow(10.0, input.options.position_decimals);
	double const output_error = input.options.mode == ApplyMode::Exact
									? 0.05
									: input.options.compact_epsilon;
	auto const repair = input.repairs.find(index);
	TrackSample const *previous = nullptr;
	for (auto& part : parts) {
		if (!part.covered) {
			frames.emplace_back();
			continue;
		}
		int const frame = input.timecodes.FrameAtTime(part.start_ms, agi::vfr::Time::START);
		auto const *sample = FindSample(input.samples, frame);
		bool const held = sample && sample->status == TrackStatus::Failed;
		if (held) {
			// A line may begin in a bounded held gap whose good predecessor
			// lies before the line. The temporal planner already validated it.
			if (!previous)
				for (auto const& s : input.samples) {
					if (s.frame >= frame)
						break;
					if (s.status == TrackStatus::Ok)
						previous = &s;
				}
			sample = previous;
		}
		if (!sample || sample->status != TrackStatus::Ok)
			return Failure("missing geometry sample at an applied frame");
		previous = sample;
		auto const mapped = ScriptTransform(*sample, input, index);
		if (!mapped) return Failure("invalid motion projection");
		auto matrix = *mapped;
		Homography const transform(matrix);
		Quad target;
		for (size_t i = 0; i < target.size(); ++i) {
			auto const point = transform.Map(base.quad[i]);
			if (!point)
				return Failure("tracked geometry crosses the perspective projection plane");
			target[i] = *point;
		}
		if (repair != input.repairs.end() && frame >= repair->second.begin()->first && frame <= repair->second.rbegin()->first) {
			if (held) return Failure("split the repair interval at held frames");
			auto const delta = RepairOffset(repair->second, frame, input.timecodes);
			auto pose = RelativeStorageTransform(*sample, {.valid = true, .center_x = input.origin_center_x,
				.center_y = input.origin_center_y}, input.model);
			if (!pose) return Failure("invalid repair pose");
			Homography const h(Matrix3(pose->matrix));
			auto inverse = h.Inverse();
			if (!inverse) return Failure("singular repair pose");
			for (size_t i = 0; i < target.size(); ++i) {
				auto point = inverse->Map({.x = target[i].x * mapping.scale_x, .y = target[i].y * mapping.scale_y});
				if (!point) return Failure("invalid repair reference");
				auto mapped_point = h.Map(*point + delta[i]);
				if (!mapped_point) return Failure("invalid repaired corner");
				target[i] = {.x = mapped_point->x / mapping.scale_x, .y = mapped_point->y / mapping.scale_y};
			}
			Rect const unit{.left = 0, .top = 0, .right = 1, .bottom = 1};
			auto const before = MakeHomography(unit, base.quad);
			auto const after = MakeHomography(unit, target);
			if (!before || !after) return Failure("repair requires a convex outline");
			auto const from_base = before.value.Matrix().Inverse();
			if (!from_base) return Failure("singular source outline");
			matrix = after.value.Matrix() * *from_base;
		}
		SolverInput solve;
		solve.source = source;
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
		// Check position precision during candidate selection and compression,
		// so an economical pose cannot crowd out another pose that survives
		// the final position rounding within the user's geometry error budget.
		solve.measure_tag_cost = [&](EvaluatedTransformState const& state,
									 SerializedTransformState const& serialized, PerspectiveScalePolicy scale_policy)
			-> std::optional<PerspectiveTagCost> {
			ForwardInput quantized = source;
			quantized.state = state;
			quantized.state.position = {.x = std::round(state.position.x * position_factor) / position_factor,
										.y = std::round(state.position.y * position_factor) / position_factor};
			auto const residual = MeasurePerspectiveResidual(quantized, target, mapping);
			if (!residual || residual.max_error > output_error)
				return std::nullopt;
			auto actual = serialized;
			actual.position = FormatAssPoint(quantized.state.position, input.options.position_decimals);
			auto const rewritten = cost_writer.Rewrite(quantized.state, actual, scale_policy,
													   PerspectiveRepresentationPolicy::Automatic);
			return rewritten ? std::optional(rewritten.cost) : std::nullopt;
		};
		auto const solved = SolvePerspectiveTags(solve);
		if (!solved)
			return Failure(std::string(DescribeSolverError(solved.error)) +
						   "; increase Position decimals or Compact error if the output precision is insufficient");
		if (solved.candidate->max_error > solve.max_error)
			return Failure("tracked geometry cannot be represented by ASS within the pixel error budget");
		// Keep the temporal planner's per-part fade tags, then compose all
		// absolute script geometry before replacing the glyph transform.
		auto const positioned = ass::RewritePlacement(std::move(part.text), seed_position);
		auto const tags = TransformGeometryTags(positioned, matrix, solve.max_error / std::max(mapping.scale_x, mapping.scale_y));
		if (!tags.success)
			return Failure(tags.error);
		if (tags.has_animated_clip)
			return Failure("animated clips must be made static before applying motion tracking");
		// Retiming touches only color and opacity. Of the seed pose channels,
		// only the serialized origin can change during attachment projection.
		auto staged_pose = source.state;
		if (staged_pose.origin) {
			auto const placement = ass::ReadSourcePlacement(tags.text);
			if (!placement.origin || placement.invalid_number || placement.invalid_arity)
				return Failure(DescribeAssStateError(AssStateError::InvalidGeometryParameter));
			staged_pose.origin = Vec2{.x = placement.origin->x, .y = placement.origin->y};
		}
		auto const rewritten = RewritePerspectiveTags(tags.text, staged_pose,
													  evaluated.value.event_style_transform, *solved.candidate);
		if (!rewritten)
			return Failure(DescribeRewriteError(rewritten.error));
		// The solver chooses precision for the pose channels independently.
		// Apply the user's position precision only to the final output, so it
		// cannot alter the reference geometry or be bypassed by a no-op rewrite.
		auto const final_text = ass::RewritePlacement(rewritten.text,
			"\\pos" + FormatAssPoint(solved.candidate->state.position, input.options.position_decimals));
		auto const staged = ass::StageDialogue(*line, final_text, std::pair{part.start_ms, part.end_ms});
		auto const written_state = PerspectiveEvent(file, staged, source.play_resolution).At(input.timecodes.TimeAtFrame(frame));
		if (!written_state)
			return Failure(DescribeAssStateError(written_state.error));
		auto const written_bounds = EvaluateAssBaseBounds({.line = &staged, .state = &written_state.value, .text_extents = input.text_extents, .layout_aspect = *layout_aspect});
		if (!written_bounds)
			return Failure(DescribeAssBoundsError(written_bounds.error));
		ForwardInput written = source;
		written.bounds = written_bounds.value;
		written.state = written_state.value.transform;
		auto const residual = MeasurePerspectiveResidual(written, target, mapping);
		if (!residual || residual.max_error > output_error)
			return Failure("written ASS geometry exceeds the pixel error budget at frame " + std::to_string(frame) +
				" (" + std::to_string(residual.max_error) + " px); increase Position decimals or Compact error");
		part.text = staged.Text.get();
		part.x0 = part.x1 = written_state.value.transform.position.x;
		part.y0 = part.y1 = written_state.value.transform.position.y;
		frames.push_back({.time = input.timecodes.TimeAtFrame(frame), .held = held, .target = target, .state = written_state.value.transform, .text = part.text});
	}

	// Compact tests serialized ASS at every source frame. Projective tag
	// interpolation is nonlinear in screen space, so scalar-channel error
	// alone cannot certify a segment. Clip paths and origins have no general
	// ASS animation; those frames remain static and identical parts merge.
	if (input.options.mode == ApplyMode::Compact && !clip && !input.options.apply_fad) {
		struct Span {
			size_t first, last;
		};
		std::vector<Span> pending;
		for (size_t i = parts.size(); i > 0;) {
			size_t const last = --i;
			while (i > 0 && parts[last].covered && parts[i - 1].covered &&
				   frames[i - 1].held == frames[last].held &&
				   (repair == input.repairs.end() || !repair->second.contains(input.timecodes.FrameAtTime(parts[i].start_ms, agi::vfr::START))))
				--i;
			pending.push_back({.first = i, .last = last});
		}
		std::vector<PlannedLinePart> compact;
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
			part.text = AnimatedText(frames[span.first], frames[span.last], static_cast<int>(agi::Time(part.start_ms)), input.options.position_decimals);
			auto const candidate = ass::StageDialogue(*line, part.text, std::pair{part.start_ms, part.end_ms});
			double worst_error = origins_match ? 0.0 : input.options.compact_epsilon + 1.0;
			size_t worst = (span.first + span.last) / 2;
			if (origins_match) {
				PerspectiveEvent const prepared(file, candidate, source.play_resolution);
				for (size_t i = span.first; i <= span.last; ++i) {
					auto const state = prepared.At(frames[i].time);
					double error = input.options.compact_epsilon + 1.0;
					if (state) {
						ForwardInput check = source;
						check.state = state.value.transform;
						auto const candidate_bounds = EvaluateAssBaseBounds({.line = &candidate, .state = &state.value, .text_extents = input.text_extents, .layout_aspect = *layout_aspect});
						if (candidate_bounds) {
							check.bounds = candidate_bounds.value;
							auto const measured = MeasurePerspectiveResidual(check, frames[i].target, mapping);
							if (measured)
								error = measured.max_error;
						}
					}
					if (error > worst_error) {
						worst_error = error;
						worst = i;
					}
				}
			}
			if (worst_error <= input.options.compact_epsilon) {
				part.x1 = frames[span.last].state.position.x;
				part.y1 = frames[span.last].state.position.y;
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
	result.needs_manual_review.clear();
	result.event_count = std::count_if(parts.begin(), parts.end(), [](auto const& part) { return part.covered; });
	result.status = result.event_count > 100 ? ApplyPlanStatus::NeedsConfirmation : ApplyPlanStatus::Ok;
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
		for (auto const& part : line.parts) {
			if (!part.covered) continue;
			auto const event = ass::StageDialogue(*line.source, part.text, std::pair{part.start_ms, part.end_ms});
			PerspectiveEvent const prepared(file, event, projection.play_resolution);
			int const start = event.Start, end = event.End;
			int const first = std::max(0, input.timecodes.FrameAtTime(start, agi::vfr::START));
			for (int frame = first; frame < input.video_frame_count; ++frame) {
				int const time = input.timecodes.TimeAtFrame(frame);
				if (time >= end) break;
				if (time < start) continue;
				auto state = prepared.At(time);
				if (!state) continue;
				auto bounds = EvaluateAssBaseBounds({.line = &event, .state = &state.value,
					.text_extents = input.text_extents, .layout_aspect = *aspect});
				if (!bounds) continue;
				projection.bounds = std::move(bounds.value);
				projection.state = state.value.transform;
				auto outline = ForwardQuad(projection);
				if (!outline) continue;
				for (auto& point : outline.quad) {
					point.x *= static_cast<double>(input.storage_width) / input.script_width;
					point.y *= static_cast<double>(input.storage_height) / input.script_height;
				}
				result.push_back({.line = index, .frame = frame, .quad = outline.quad});
			}
		}
	}
	return result;
}

} // namespace aegisub::motion_track
