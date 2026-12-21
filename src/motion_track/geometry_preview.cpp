#include "geometry_preview.h"
#include "../ass/output_export.h"
#include "../ass/workspace.h"
#include "../ass_io_core.h"
#include "../perspective_ass_state.h"

#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <span>
#include <tuple>

namespace aegisub::motion_track {
namespace {
using namespace perspective;

// Geometry is the only writable channel. Restrict both sides to one explicit
// drawing so changing event clocks cannot retime a protected animation.
std::string_view Drawing(ass::SyntaxTree const& tree, bool source) {
	auto const& blocks = tree.Blocks();
	if (blocks.size() != 2 || blocks.front().kind != ass::BlockKind::Override || blocks.back().kind != ass::BlockKind::Drawing || !tree.Diagnostics().empty()) return {};
	int drawing = 0, alignment = 0;
	for (auto const& tag : tree.Tags()) {
		auto name = tree.Slice(tag.name);
		if (name == "p" && tree.Slice(tag.argument) == "1" && !tag.parent)
			++drawing;
		else if (name == "an" && tree.Slice(tag.argument) == "7" && !tag.parent)
			++alignment;
		else if (name != "pos" && name != "org" && name != "fax" && name != "fay" && name != "fscx" && name != "fscy" && name != "frx" && name != "fry" && name != "frz" && (source || (name != "move" && name != "t")))
			return {};
	}
	// The writer omits an7 when the event style already supplies it. Check
	// the effective output alignment for every model and frame below.
	if (drawing != 1 || alignment > 1 || (source && !alignment)) return {};
	return tree.Slice(blocks.back().span);
}

bool CheckLine(AssFile& file, AssDialogue const& original, AssFile& loaded, std::span<AssDialogue const *const> parts, ApplyPlanInput const& input, GeometryErrorSample& error) {
	auto tree = ass::ParseDialogueText(original.Text.get());
	auto body = Drawing(*tree, true);
	if (body.empty() || parts.empty()) return false;
	int const start = original.Start.GetMillisecond(), end = original.End.GetMillisecond();
	if (input.timecodes.FrameAtTime(start, agi::vfr::Time::START) != input.direction_domain.first ||
		input.timecodes.FrameAtTime(end, agi::vfr::Time::END) != input.direction_domain.last) return false;
	auto inspect = [&](AssFile& script, AssDialogue const& line, ass::Snapshot const& text) {
		auto event = ass::InspectEvent(script, line, text, error.target);
		event.context.storage_width = input.storage_width;
		event.context.storage_height = input.storage_height;
		event.context.project_position = true;
		return event;
	};
	auto snapshot = inspect(file, original, tree);
	auto pose = ReadLanguageTransform(snapshot, start);
	if (!pose || pose->alignment != 7 || pose->outline_x || pose->outline_y || pose->shadow_x || pose->shadow_y) return false;
	ForwardInput projection;
	projection.play_resolution = {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)};
	projection.video_storage_resolution = Resolution{.width = static_cast<double>(input.storage_width), .height = static_cast<double>(input.storage_height)};
	auto const& ctx = snapshot.context;
	if (ctx.layout_width > 0 && ctx.layout_height > 0) projection.layout_resolution = Resolution{.width = static_cast<double>(ctx.layout_width), .height = static_cast<double>(ctx.layout_height)};
	auto aspect = ResolvePerspectiveLayoutAspect(projection);
	auto state = EvaluateEffectiveAssState({.file = &file, .line = &original, .play_resolution = projection.play_resolution, .capture_time_ms = start});
	if (!aspect || !state || !state.CanApply()) return false;
	auto bounds = EvaluateAssBaseBounds({.line = &original, .state = &state.value, .layout_aspect = *aspect});
	if (!bounds || bounds.value.kind != BoundsKind::Drawing) return false;
	projection.bounds = std::move(bounds.value);
	projection.state = *pose;
	auto base = ForwardQuad(projection);
	if (!base) return false;
	double const sx = static_cast<double>(input.storage_width) / input.script_width, sy = static_cast<double>(input.storage_height) / input.script_height;
	// Follow raw storage-space matrices, independently of the planner's script
	// conversion, frame splits and cached poses. Each part must own a sample.
	int boundary = start;
	auto sample = input.samples.begin();
	TrackSample const *previous = nullptr;
	for (auto part : parts) {
		if (part->Start.GetMillisecond() != boundary || part->End.GetMillisecond() <= boundary) return false;
		boundary = part->End.GetMillisecond();
		auto output = ass::ParseDialogueText(part->Text.get());
		if (Drawing(*output, false) != body) return false;
		auto event = inspect(loaded, *part, output);
		auto before = sample;
		for (; sample != input.samples.end(); ++sample) {
			int time = input.timecodes.TimeAtFrame(sample->frame);
			if (time >= boundary) break;
			if (time < part->Start.GetMillisecond()) return false;
			if (sample->status == TrackStatus::Ok) previous = &*sample;
			if (!previous) return false;
			auto actual = ReadLanguageTransform(event, time);
			if (!actual || actual->alignment != 7) return false;
			projection.state = *actual;
			auto projected = ForwardQuad(projection);
			if (!projected) return false;
			auto const& m = previous->transform.matrix;
			for (size_t i = 0; i < base.quad.size(); ++i) {
				double x = base.quad[i].x * sx - input.origin_center_x, y = base.quad[i].y * sy - input.origin_center_y;
				double w = m[6] * x + m[7] * y + m[8];
				if (!(w > 0) || !std::isfinite(w)) return false;
				double delta = std::hypot(projected.quad[i].x * sx - input.origin_center_x - (m[0] * x + m[1] * y + m[2]) / w, projected.quad[i].y * sy - input.origin_center_y - (m[3] * x + m[4] * y + m[5]) / w);
				if (!std::isfinite(delta)) return false;
				if (error.frame < 0 || delta > error.pixels) {
					error.frame = sample->frame;
					error.pixels = delta;
				}
				++error.corners;
			}
		}
		if (sample == before) return false;
	}
	return boundary == end && sample == input.samples.end();
}

std::optional<GeometryCopy> Compare(AssFile& file, MotionTrackApplySource& source, ApplyPlanInput const& input, ass::LanguageTargets targets) {
	auto originals = source.Targets();
	auto plan = BuildApplyPlan(file, originals, input);
	if (!plan.has_mutations() || plan.lines.size() != originals.size()) return {};
	std::string message;
	auto prepared = source.Prepare(file, plan, input.timecodes, message);
	if (!prepared) return {};
	auto& staged = prepared->Candidate();
	auto dir = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-geometry-%%%%%%%%%%%%%%%%");
	auto path = dir / "copy.ass";
	if (!std::filesystem::create_directory(dir)) throw std::runtime_error("temporary_directory_conflict");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code ec;
		std::filesystem::remove(path, ec);
		if (ec) LOG_W("motion/preview") << ec.message();
		std::filesystem::remove(dir, ec);
		if (ec) LOG_W("motion/preview") << ec.message();
	});
	WriteAssFileForCore(&staged, path, input.timecodes, "UTF-8", {.write_extradata = true});
	auto loaded = std::make_unique<AssFile>();
	ReadAssFileForCore(loaded.get(), path, "UTF-8");
	// Quantize only planned boundaries. Even an unselected timestamp change
	// invalidates this detached copy.
	for (auto line : prepared->Outputs()) {
		line->Start = static_cast<int>(line->Start);
		line->End = static_cast<int>(line->End);
	}
	if (!ass::SameScript(staged, *loaded)) return {};
	std::map<AssDialogue const *, AssDialogue const *> reopened;
	auto row = loaded->Events.begin();
	for (auto const& line : staged.Events) reopened.emplace(&line, &*row++);
	GeometryCopy copy{.mode = input.options.mode, .document = std::move(loaded), .bytes = std::filesystem::file_size(path), .events = prepared->Outputs().size(), .errors = {}};
	for (auto target : targets.Models()) {
		GeometryErrorSample error{.target = target};
		auto output = prepared->Outputs().begin();
		for (auto const& line : plan.lines) {
			std::vector<AssDialogue const *> parts;
			parts.reserve(line.parts.size());
			for (size_t i = 0; i < line.parts.size(); ++i) parts.push_back(reopened.at(*output++));
			if (!CheckLine(file, *line.source, *copy.document, parts, input, error)) return {};
		}
		if (error.frame < 0 || error.pixels > (copy.mode == ApplyMode::Exact ? 0.05 : input.options.compact_epsilon)) return {};
		copy.errors.push_back(error);
	}
	return copy;
}
}

GeometryPreview PreviewGeometry(AssFile& file, MotionTrackApplySource& source, ApplyPlanInput input, ass::LanguageTargets targets, ass::OutputRank rank) {
	GeometryPreview result;
	auto [first, last] = input.direction_domain;
	if (targets.mod || (!targets.libass && !targets.vsfilter) || (rank != ass::OutputRank::Bytes && rank != ass::OutputRank::Editability) ||
		(input.model != TrackModel::Affine && input.model != TrackModel::Homography) || input.options.smooth_frames || input.options.stabilization.enable || input.options.apply_fad ||
		!input.timecodes.IsLoaded() || input.video_frame_count <= 0 || input.video_frame_count != source.Snapshot().video_frame_count ||
		first < 0 || last < first || last >= input.video_frame_count || input.samples.size() != static_cast<size_t>(last - first + 1) ||
		input.script_width != file.GetScriptInfoAsInt("PlayResX") || input.script_height != file.GetScriptInfoAsInt("PlayResY") || !MotionTrackSourceIsCurrent(file, source.Snapshot(), input.timecodes)) return result;
	for (int frame = first; frame <= last; ++frame) {
		auto const& sample = input.samples[frame - first];
		if (sample.frame != frame || sample.model != input.model || (sample.status != TrackStatus::Ok && sample.status != TrackStatus::Failed)) return result;
	}
	for (auto mode : {ApplyMode::Exact, ApplyMode::Compact}) {
		input.options.mode = mode;
		if (auto copy = Compare(file, source, input, targets)) result.verified.push_back(std::move(*copy));
	}
	// Fewer replacement events require fewer independent edits. Keep Exact on ties.
	std::ranges::stable_sort(result.verified, [rank](auto const& a, auto const& b) {
		if (rank == ass::OutputRank::Bytes) return std::tie(a.bytes, a.events) < std::tie(b.bytes, b.events);
		return std::tie(a.events, a.bytes) < std::tie(b.events, b.bytes);
	});
	return result;
}
}
