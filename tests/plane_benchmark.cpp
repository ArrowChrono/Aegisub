// Opt-in measurements. Keep I/O and the independent output checks outside timed regions.
#include "ass/workspace.h"
#include "ass_io_core.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "automation/automation_text_extents.h"
#include "include/aegisub/subtitles_provider.h"
#include "motion_track/geometry_preview.h"
#include "plane_edit/registration.h"
#include "motion_track/raw_batch_motion_frame_reader.h"
#include "plane_edit/translation_backend.h"
#include "motion_track/session.h"
#include "perspective_apply_plan.h"
#include "perspective_ass_state.h"
#include "video_provider_manager.h"
#include "video_analysis/local_features.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <windows.h>
#include <psapi.h>
#undef GetMessage

#include <algorithm>
#include <array>
#include <optional>
#include <vector>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>

namespace {
using namespace aegisub::motion_track;
using aegisub::plane_edit::TranslationTrackerBackend;
using namespace perspective;
using Clock = std::chrono::steady_clock;

constexpr int trials = 3;
int measurements = 0;

double Milliseconds(Clock::time_point start) {
	return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

bool Measure(AssStyle *style, std::string const& text, double& width, double& height,
			 double& descent, double& leading) {
	++measurements;
	return Automation4::CalculateAutomationTextExtents(*style, text, width, height, descent, leading);
}

struct Fixture {
	AssFile file;
	AssDialogue *line;
	PerspectiveApplyContext context;

	Fixture() {
		file.LoadDefault({.set_resolution = true, .resolution_width = 640, .resolution_height = 360});
		auto& style = file.Styles.front();
		style.font = "Arial";
		style.fontsize = 28;
		style.outline_w = style.shadow_w = 0;
		style.UpdateData();
		line = &file.Events.front();
		line->Row = 0;
		line->Start = 0;
		line->End = 5000;
		line->Text = R"({\an7\pos(160,120)}Plane tracking)";
		context.frame_number = 0;
		context.play_resolution = {.width = 640, .height = 360};
		context.video_storage_resolution = context.play_resolution;
	}
};

void FeatureQueries(aegisub::video_analysis::BgraView const& image, std::string_view name,
					double left, double top, bool corner) {
	using namespace aegisub::video_analysis;
	bool const negative = name == "flat" || name == "stripes";
	std::array<double, 512> times{};
	double max_error = 0;
	int hits = 0;
	int misses = 0;
	int wrong = 0;
	for (size_t i = 0; i < times.size(); ++i) {
		double const x = left + (i * 3 % 17) - 8;
		double const y = top + (i * 7 % 17) - 8;
		ImagePoint const origin{.x = x, .y = y};
		ImagePoint const right{.x = x + 300, .y = y};
		ImagePoint const bottom{.x = x, .y = y + 180};
		std::optional<double> error;
		auto const start = Clock::now();
		if (corner) {
			auto result = FindLocalCorner(image, origin, bottom, right);
			times[i] = Milliseconds(start) * 1000;
			if (result) {
				error = std::hypot(result->point.x - left, result->point.y - top);
			}
		}
		else {
			auto result = FindLocalEdge(image, origin, right);
			times[i] = Milliseconds(start) * 1000;
			if (result) {
				error = std::max(std::abs(result->first.y - top), std::abs(result->second.y - top));
			}
		}
		if (!error) {
			if (!negative) {
				++misses;
			}
			continue;
		}
		max_error = std::max(*error, max_error);
		if (negative || *error > .25) {
			++wrong;
		}
		else {
			++hits;
		}
	}
	std::ranges::sort(times);
	std::cout << image.height << ',' << name << ',' << (corner ? "corner" : "edge") << ','
			  << hits << ',' << misses << ',' << wrong << ',' << max_error << ','
			  << (times[255] + times[256]) / 2 << ',' << times[486] << ',' << times.back() << '\n';
}

unsigned char FeaturePixel(std::string_view name, int x, int y, double left, double top, std::mt19937& rng) {
	double const u = x + .5 - left;
	double const v = y + .5 - top;
	double d = std::min(u, v);
	if (name == "round" && u < 10 && v < 10) {
		d = 10 - std::hypot(u - 10, v - 10);
	}
	double a = name == "blur" ? .5 + (.5 * std::erf(d / 2.)) : std::clamp(d + .5, 0., 1.);
	if (name == "occluded" && u > 120 && u < 178) {
		a = v > 6 ? 1. : 0.;
	}
	if (name == "flat") {
		a = .25;
	}
	if (name == "stripes") {
		a = (y / 4) % 2;
	}
	auto value = std::lround(24 + (200 * a));
	if (name == "noise") {
		value += static_cast<int>(rng() % 13) - 6 + (((x / 8) + (y / 8)) % 2 != 0 ? 3 : -3);
	}
	return static_cast<unsigned char>(value);
}

void Features() {
	std::cout << "height,fixture,kind,hits,misses,false,max_px,median_us,p95_us,max_us\n";
	for (int h : {1080, 2160}) {
		int const w = h * 16 / 9;
		std::vector<unsigned char> pixels(w * h * 4, 24);
		aegisub::video_analysis::BgraView const image{.data = pixels.data(), .stride = 4 * w, .width = w, .height = h};
		for (std::string_view name : {"clean", "antialias", "blur", "round", "occluded", "noise", "flat", "stripes"}) {
			std::mt19937 rng(23122026);
			double const left = (w / 2.) + (name == "clean" ? 0 : .32);
			double const top = (h / 2.) + (name == "clean" ? 0 : .74);
			for (int y = (h / 2) - 64; y < (h / 2) + 230; ++y) {
				for (int x = (w / 2) - 64; x < (w / 2) + 360; ++x) {
					auto const value = FeaturePixel(name, x, y, left, top, rng);
					std::fill_n(&pixels[((y * w) + x) * 4], 3, value);
				}
			}
			for (bool corner : {false, true}) {
				FeatureQueries(image, name, left, top, corner);
			}
		}
	}
}

void Static() {
	Fixture fixture;
	auto capture = CapturePerspectiveSource(fixture.file, *fixture.line, fixture.context, Measure);
	if (!capture) throw std::runtime_error(DescribePerspectivePlanError(capture.error));
	auto const& source = *capture.source;
	auto desired = source.forward_input.state;
	desired.scale_x = 118;
	desired.scale_y = 92;
	desired.shear_x = 0.16;
	desired.rotation_x = 21;
	desired.rotation_y = -17;
	desired.rotation_z = 13;
	auto target = ForwardQuad(source.forward_input, desired);
	if (!target) throw std::runtime_error(DescribeForwardError(target.error));
	std::cout << "trial,solve_ms,mutation_ms\n";
	for (int trial = 0; trial <= trials; ++trial) {
		for (int i = 0; i < 100; ++i) {
			SolverInput input;
			input.target = target.quad;
			input.target[2].x += i * 0.01;
			input.maximum_decimals = 4;
			PreparePerspectiveSolverInput(source, input);
			auto start = Clock::now();
			auto solved = SolvePerspectiveTags(input);
			auto solve = Milliseconds(start);
			if (!solved) throw std::runtime_error(DescribeSolverError(solved.error));
			start = Clock::now();
			auto plan = BuildPerspectiveMutationPlan(fixture.file, fixture.context, source, input.target, input.max_error, Measure,
													 input.scale_policy, input.representation_policy, input.maximum_decimals);
			auto mutation = Milliseconds(start);
			if (!plan) throw std::runtime_error(DescribePerspectivePlanError(plan.error));
			if (trial != 0) std::cout << trial << ',' << solve << ',' << mutation << '\n';
		}
	}
}

ApplyPlanInput Trajectory(int frames) {
	ApplyPlanInput input;
	input.timecodes = agi::vfr::Framerate(25.0);
	input.storage_width = input.script_width = 640;
	input.storage_height = input.script_height = 360;
	input.origin_center_x = 160;
	input.origin_center_y = 120;
	input.decode_interval = input.direction_domain = {.first = 0, .last = frames - 1};
	input.video_frame_count = frames;
	input.model = TrackModel::Homography;
	input.options.position_decimals = 4;
	input.text_extents = Measure;
	for (int i = 0; i < frames; ++i) {
		double const wave = std::sin(i * 0.04);
		double const dx = i * 0.5, dy = i * 0.125;
		double const p = 0.00035 * wave, q = -0.00015 * wave;
		TrackSample sample;
		sample.frame = i;
		sample.model = input.model;
		sample.status = TrackStatus::Ok;
		sample.center_x = input.origin_center_x + dx;
		sample.center_y = input.origin_center_y + dy;
		sample.transform.matrix = {1 + 0.08 * wave + dx * p, 0.03 * wave + dx * q, dx,
								   0.01 * wave + dy * p, 1 - 0.06 * wave + dy * q, dy, p, q, 1};
		input.samples.push_back(sample);
	}
	return input;
}

void Plan() {
	std::cout << "frames,mode,trial,plan_ms,project_ms,plan_measures,project_measures,events\n";
	for (int frames : {100, 300}) {
		Fixture fixture;
		auto input = Trajectory(frames);
		fixture.line->End = input.timecodes.TimeAtFrame(frames - 1, agi::vfr::Time::END);
		for (auto mode : {ApplyMode::Exact, ApplyMode::Compact}) {
			input.options.mode = mode;
			for (int trial = 0; trial <= trials; ++trial) {
				measurements = 0;
				auto start = Clock::now();
				auto plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
				auto build = Milliseconds(start);
				if (!plan.has_mutations()) throw std::runtime_error(plan.message);
				int const measure_plan = measurements;
				start = Clock::now();
				auto outlines = ProjectPlan(fixture.file, plan, input);
				auto project = Milliseconds(start);
				if (outlines.size() != input.samples.size()) throw std::runtime_error("Incomplete projected trajectory");
				for (int frame = 0; frame < frames; ++frame)
					if (outlines[frame].frame != frame) throw std::runtime_error("Unexpected projected frame");
				if (trial != 0) std::cout << frames << ',' << (mode == ApplyMode::Exact ? "exact" : "compact") << ',' << trial
										  << ',' << build << ',' << project << ',' << measure_plan << ',' << measurements - measure_plan << ',' << plan.event_count << '\n';
			}
		}
	}
}

// The detached preview only exposes accepted copies. Measure the rejected
// plans too, using the known untransformed rectangle and the saved bytes.
GeometryErrorSample MeasureDrawing(AssFile& loaded, ApplyPlanInput const& input, aegisub::ass::Target target) {
	int const frames = input.video_frame_count;
	ForwardInput projection;
	projection.play_resolution = {.width = 640, .height = 360};
	projection.video_storage_resolution = projection.layout_resolution = projection.play_resolution;
	projection.bounds.kind = BoundsKind::Drawing;
	projection.bounds.rectangle = {.left = 0, .top = 0, .right = 120, .bottom = 40};
	auto const corners = MakeQuad(projection.bounds.rectangle);
	GeometryErrorSample result{.target = target};
	int frame = 0;
	int boundary = 0;
	for (auto const& line : loaded.Events) {
		if (line.Start.GetMillisecond() != boundary || !line.Text.get().ends_with("}m 0 0 l 120 0 120 40 0 40"))
			throw std::runtime_error("Changed drawing or noncontiguous output");
		boundary = line.End.GetMillisecond();
		auto event = aegisub::ass::InspectEvent(loaded, line, aegisub::ass::ParseDialogueText(line.Text.get()), target);
		event.context.storage_width = input.storage_width;
		event.context.storage_height = input.storage_height;
		event.context.project_position = true;
		if (frame >= frames || input.timecodes.TimeAtFrame(frame) >= boundary) throw std::runtime_error("Event without a visible frame");
		for (; frame < frames && input.timecodes.TimeAtFrame(frame) < boundary; ++frame) {
			auto pose = ReadLanguageTransform(event, input.timecodes.TimeAtFrame(frame));
			if (!pose || pose->alignment != 7) throw std::runtime_error("Unresolved saved pose");
			auto actual = ForwardQuad(projection, *pose);
			if (!actual) throw std::runtime_error(DescribeForwardError(actual.error));
			auto const& m = input.samples[frame].transform.matrix;
			for (size_t i = 0; i < corners.size(); ++i) {
				auto const [x, y] = corners[i];
				double const z = m[6] * x + m[7] * y + m[8];
				double const delta = std::hypot(actual.quad[i].x - 160 - (m[0] * x + m[1] * y + m[2]) / z,
												actual.quad[i].y - 120 - (m[3] * x + m[4] * y + m[5]) / z);
				if (!std::isfinite(delta)) throw std::runtime_error("Nonfinite corner error");
				++result.corners;
				if (result.frame < 0 || delta > result.pixels) {
					result.pixels = delta;
					result.frame = frame;
				}
			}
		}
	}
	if (frame != frames || boundary != input.timecodes.TimeAtFrame(frames - 1, agi::vfr::Time::END)) throw std::runtime_error("Missing output coverage");
	return result;
}

void Output(std::filesystem::path const& directory) {
	Fixture fixture;
	fixture.line->Text = R"({\an7\pos(160,120)\p1}m 0 0 l 120 0 120 40 0 40)";
	std::cout << "frames,mode,events,tags,bytes,libass_px,libass_frame,vsfilter_px,vsfilter_frame,accepted\n";
	for (int frames : {24, 120, 300}) {
		auto input = Trajectory(frames);
		fixture.line->End = input.timecodes.TimeAtFrame(frames - 1, agi::vfr::Time::END);
		MotionTrackApplySource original;
		original.Capture(fixture.file, {fixture.line}, input.timecodes, frames);
		auto preview = PreviewGeometry(fixture.file, original, input, {}, aegisub::ass::OutputRank::Bytes);
		for (auto mode : {ApplyMode::Exact, ApplyMode::Compact}) {
			input.options.mode = mode;
			auto plan = BuildApplyPlan(fixture.file, original.Targets(), input);
			if (!plan.has_mutations()) throw std::runtime_error(plan.message);
			std::string error;
			auto staged = original.Prepare(fixture.file, plan, input.timecodes, error);
			if (!staged) throw std::runtime_error(error);
			auto const *name = mode == ApplyMode::Exact ? "exact" : "compact";
			auto path = directory / (std::to_string(frames) + "-" + name + ".ass");
			if (std::filesystem::exists(path)) throw std::runtime_error("Use a fresh directory for ASS copies");
			WriteAssFileForCore(&staged->Candidate(), path, input.timecodes, "UTF-8", {.write_extradata = true});
			auto loaded = ReadAssFileForCore(path, "UTF-8");
			size_t tags = 0;
			for (auto const& line : loaded.Events)
				tags += aegisub::ass::ParseDialogueText(line.Text.get())->Tags().size();
			std::cout << frames << ',' << name << ',' << loaded.Events.size() << ',' << tags << ',' << std::filesystem::file_size(path);
			bool within_budget = true;
			for (auto target : {aegisub::ass::Target::Libass, aegisub::ass::Target::VSFilter}) {
				auto const measured = MeasureDrawing(loaded, input, target);
				std::cout << ',' << measured.pixels << ',' << measured.frame;
				within_budget &= measured.pixels <= (mode == ApplyMode::Exact ? 0.05 : input.options.compact_epsilon);
			}
			bool const accepted = std::ranges::find(preview.verified, mode, &GeometryCopy::mode) != preview.verified.end();
			if (accepted != within_budget) throw std::runtime_error("Saved geometry disagrees with detached preview");
			std::cout << ',' << accepted << '\n';
		}
	}
}

void Track(char const *path, TrackModel model, int frames, RoiRect roi, int first = 0, int seed = -1) {
	auto source = VideoProviderFactory::GetProviderWithPreferred(agi::fs::PathFromString(path), {}, "LsmasNative", nullptr, {}, size_t{0});
	if (source->GetDecoderName() != "LsmasNative") throw std::runtime_error("Unexpected video provider");
	AsyncVideoProvider provider(std::move(source), nullptr, {});
	auto const id = provider.GetRawVideoIdentity();
	bool const directed = seed >= 0;
	if (!directed) seed = frames / 2;
	if (first < 0 || frames < 3 || first > frames - 3 || frames > id.frame_count || roi.w < 4 || roi.h < 4 || roi.x < 0 || roi.y < 0 || roi.x > id.width - roi.w || roi.y > id.height - roi.h)
		throw std::runtime_error("Invalid benchmark range or ROI");
	FrameInterval const range{.first = first, .last = frames - 1};
	SessionDomains const domains{.decode_interval = range, .direction_domain = range, .video_frame_count = frames, .storage_width = id.width, .storage_height = id.height};
	auto const leases = VideoProviderLeaseState::Create();
	Fixture fixture;
	auto const fps = provider.GetFPS();
	fixture.file.SetResolution(ScriptResolutionType::PlayRes, id.width, id.height);
	fixture.line->Start = fps.TimeAtFrame(first, agi::vfr::Time::START);
	fixture.line->End = fps.TimeAtFrame(frames - 1, agi::vfr::Time::END);
	fixture.line->Text = R"({\an7\pos()" + std::to_string(roi.x) + "," + std::to_string(roi.y) + R"()\p1}m 0 0 l 64 0 64 48 0 48)";
	std::cout << "trial,decode_crop_ms,registration_ms,analyze_ms,plan_and_projection_ms,total_ms,peak_bytes,reads,steps,stop,plan_status,events,outlines,frame,status,failure,m00,m01,m02,m10,m11,m12,m20,m21,m22,defocus\n";
	for (int trial = directed ? 1 : 0; trial <= (directed ? 1 : trials); ++trial) {
		std::unique_ptr<TrackerBackend> backend;
		if (model == TrackModel::Translation)
			backend = std::make_unique<TranslationTrackerBackend>();
		else
			backend = std::make_unique<aegisub::plane_edit::PlanarTrackerBackend>(model, directed);
		auto direction = !directed ? TrackDirection::Bidirectional : seed == first ? TrackDirection::Forward : TrackDirection::Backward;
		MotionTrackSession session(domains, roi, direction, model);
		session.SetBackendSeed(seed, roi, roi.x + (roi.w - 1) * .5, roi.y + (roi.h - 1) * .5);
		auto handle = leases->Acquire();
		double decode = 0, registration = 0;
		int reads = 0, steps = 0;
		AnalyzeRunHooks hooks;
		hooks.observe_duration = [&](std::string_view phase, double ms) {
			if (phase == "motion.registration") {
				registration += ms;
				++steps;
			} else if (phase == "motion.decode_crop") {
				decode += ms;
				++reads;
			} else if (phase == "motion.window_crop") {
				decode += ms;
			}
		};
		RawBatchMotionFrameReader reader(provider, id, hooks.observe_duration);
		auto start = Clock::now();
		auto stop = session.RunAnalyze(reader, *backend, handle, hooks);
		auto elapsed = Milliseconds(start);
		auto snapshot = session.Capture();
		if (stop != AnalyzeStopReason::Completed && stop != AnalyzeStopReason::ConsecutiveFailures)
			throw std::runtime_error("Analysis stopped: " + snapshot->diagnostic_message);
		auto const plan_start = Clock::now();
		ApplyPlanInput input;
		FillApplyInputFromSnapshot(input, *snapshot);
		FillApplyInputScriptResolution(input, fixture.file);
		input.video_frame_count = frames;
		input.timecodes = fps;
		input.seed_time_ms = fps.TimeAtFrame(seed, agi::vfr::Time::START);
		input.text_extents = Measure;
		input.options.mode = ApplyMode::Compact;
		input.options.position_decimals = 4;
		auto plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
		auto const outlines = plan.has_mutations() ? ProjectPlan(fixture.file, plan, input).size() : 0;
		auto const planning = Milliseconds(plan_start);
		auto const total = Milliseconds(start);
		if (trial == 0) continue;
		if (!plan.has_mutations()) std::cerr << "trial " << trial << ": " << plan.message << '\n';
		PROCESS_MEMORY_COUNTERS memory{};
		if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory)) throw std::runtime_error("Cannot read peak working set");
		for (auto const& sample : snapshot->samples) {
			std::cout << trial << ',' << decode << ',' << registration << ',' << elapsed << ',' << planning << ',' << total << ',' << memory.PeakWorkingSetSize << ',' << reads << ',' << steps << ','
					  << static_cast<int>(stop) << ',' << static_cast<int>(plan.status) << ',' << plan.event_count << ',' << outlines << ',' << sample.frame << ',' << static_cast<int>(sample.status) << ',' << static_cast<int>(sample.failure);
			for (double value : sample.transform.matrix) std::cout << ',' << value;
			std::cout << ',' << sample.defocus << '\n';
		}
	}
}
}

int main(int argc, char **argv) {
	try {
		agi::dispatch::Init([](agi::dispatch::Thunk const& task) { task(); });
		auto shutdown = agi::make_scope_exit([] { agi::dispatch::Shutdown(); });
		agi::log::LogSink sink;
		agi::log::log = &sink;
		auto reset = agi::make_scope_exit([] { agi::log::log = nullptr; });
		std::cout << std::setprecision(12);
		std::string_view command = argc > 1 ? argv[1] : "";
		if (command == "static" && argc == 2)
			Static();
		else if (command == "features" && argc == 2) {
			Features();
		}
		else if (command == "plan" && argc == 2)
			Plan();
		else if (command == "output" && argc == 3)
			Output(agi::fs::PathFromString(argv[2]));
		else if (command == "track-range" && argc == 9) {
			int const seed = std::stoi(argv[3]), end = std::stoi(argv[4]);
			if (std::min(seed, end) < 0 || std::max(seed, end) == std::numeric_limits<int>::max())
				throw std::invalid_argument("Invalid frame range");
			RoiRect const roi{.x = std::stoi(argv[5]), .y = std::stoi(argv[6]), .w = std::stoi(argv[7]), .h = std::stoi(argv[8])};
			Track(argv[2], TrackModel::Similarity, std::max(seed, end) + 1, roi, std::min(seed, end), seed);
		}
		else if (command == "track" && argc == 7) {
			int const frames = std::stoi(argv[4]);
			RoiRect const roi{.x = std::stoi(argv[5]), .y = std::stoi(argv[6]), .w = 64, .h = 48};
			std::string_view model = argv[3];
			if (model == "translation")
				Track(argv[2], TrackModel::Translation, frames, roi);
			else if (model == "similarity")
				Track(argv[2], TrackModel::Similarity, frames, roi);
			else if (model == "affine")
				Track(argv[2], TrackModel::Affine, frames, roi);
			else if (model == "homography")
				Track(argv[2], TrackModel::Homography, frames, roi);
			else
				throw std::invalid_argument("Unknown motion model");
		}
		else
			throw std::invalid_argument("Usage: plane-benchmark static|plan|features|output DIRECTORY|track VIDEO MODEL FRAMES X Y|track-range VIDEO SEED END X Y WIDTH HEIGHT");
		std::cout.flush();
		if (!std::cout) throw std::runtime_error("Could not write benchmark output");
		return 0;
	}
	catch (agi::Exception const& error) {
		std::cerr << error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::cerr << error.what() << '\n';
	}
	return 1;
}
