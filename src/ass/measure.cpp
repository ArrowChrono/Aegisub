#include "measure.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_style.h"
#include "../kasane_runtime.h"
#include "../libass_runtime.h"
#include "../subtitles_provider_input.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <utility>

namespace aegisub::measure {
namespace {
constexpr Status ok{.state = "ok", .reason = "ok"}, empty{.state = "empty", .reason = "no_pixels"};
void Fail(Sample& s, Status status) {
	s.status = s.logical.status = s.ink.status = s.coverage.status = status;
}

Status Canvas(AssFile const& file, Options& o) {
	auto dimension = [&](char const *name) {
		auto text = file.GetScriptInfo(name);
		if (text.empty()) return 0;
		int value = 0;
		auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
		return error == std::errc{} && end == text.data() + text.size() && value > 0 ? value : -1;
	};
	o.play_width = dimension("PlayResX");
	o.play_height = dimension("PlayResY");
	o.layout_width = dimension("LayoutResX");
	o.layout_height = dimension("LayoutResY");
	if ((o.layout_width || o.layout_height) && (o.layout_width <= 0 || o.layout_height <= 0)) return {.state = "missing_context", .reason = "invalid_layout_resolution"};
	if (!o.play_width && !o.play_height) {
		o.play_width = o.layout_width;
		o.play_height = o.layout_height;
	}
	if (o.play_width <= 0 || o.play_height <= 0) return {.state = "missing_context", .reason = "missing_play_resolution"};
	if (o.play_canvas) {
		o.output_width = o.storage_width = o.play_width;
		o.output_height = o.storage_height = o.play_height;
	}
	if (o.output_width <= 0 || o.output_height <= 0 || o.storage_width <= 0 || o.storage_height <= 0) return {.state = "missing_context", .reason = "incomplete_canvas"};
	if (std::max({o.output_width, o.output_height, o.storage_width, o.storage_height}) > 32768 || static_cast<int64_t>(o.output_width) * o.output_height > 67108864) return {.state = "unsupported", .reason = "canvas_too_large"};
	return ok;
}
Bound Box(Options const& o, bool logical, double x, double y, double w, double h) {
	if (!std::isfinite(x + w) || !std::isfinite(y + h) || w < 0 || h < 0) return {};
	if (w == 0 || h == 0) return {.status = empty};
	double sx = 1, sy = 1;
	if (logical && o.output) {
		sx = static_cast<double>(o.output_width) / o.play_width;
		sy = static_cast<double>(o.output_height) / o.play_height;
	}
	if (!logical && !o.output) {
		sx = static_cast<double>(o.play_width) / o.output_width;
		sy = static_cast<double>(o.play_height) / o.output_height;
	}
	return {.status = ok, .rect = Rectangle{.left = x * sx, .top = y * sy, .right = (x + w) * sx, .bottom = (y + h) * sy}};
}
using Groups = std::map<std::pair<int, int>, std::vector<Sample *>>;
void FailGroups(Groups const& groups, Status status) {
	for (auto const& group : groups)
		for (auto *s : group.second) Fail(*s, status);
}

Bound Pixels(ASS_Image const *image, Options const& o) {
	int left = o.output_width, top = o.output_height, right = 0, bottom = 0;
	for (; image; image = image->next) {
		if ((image->color & 255) == 255 || image->w <= 0 || image->h <= 0) continue;
		if (!image->bitmap || image->stride < image->w) return {};
		int64_t dx = image->dst_x, dy = image->dst_y;
		int x0 = static_cast<int>(std::clamp<int64_t>(dx, 0, o.output_width));
		int y0 = static_cast<int>(std::clamp<int64_t>(dy, 0, o.output_height));
		auto x1 = std::min<int64_t>(dx + image->w, o.output_width), y1 = std::min<int64_t>(dy + image->h, o.output_height);
		for (int y = y0; y < y1; ++y) {
			auto row = image->bitmap + (y - dy) * image->stride;
			for (int x = x0; x < x1; ++x)
				if (row[x - dx] * (255 - (image->color & 255)) >= 255) {
					left = std::min(left, x);
					top = std::min(top, y);
					right = std::max(right, x + 1);
					bottom = std::max(bottom, y + 1);
				}
		}
	}
	if (right <= left) return {.status = empty};
	return Box(o, false, left, top, right - left, bottom - top);
}

std::vector<char> IsolatedInput(std::vector<char> const& bytes, size_t header, SerializedDialogue const& row) {
	std::vector<char> input(bytes.data(), bytes.data() + header);
	input.insert(input.end(), bytes.data() + row.begin, bytes.data() + row.begin + row.length + 1);
	return input;
}

void Libass(Options const& o, Groups const& groups, std::vector<char> const& bytes, size_t header, std::vector<SerializedDialogue> const& rows, std::function<void()> const& check_cancel) {
	if (!o.isolated || !o.coverage) return FailGroups(groups, {.state = "unsupported", .reason = "isolated_coverage_only"});
	if (!libass::runtime::IsAvailable()) return FailGroups(groups, {.state = "unavailable", .reason = "libass_runtime"});
	auto const& api = libass::runtime::GetApi();
	std::unique_ptr<ASS_Library, decltype(api.ass_library_done)> library(api.ass_library_init(), api.ass_library_done);
	if (!library) return;
	api.ass_set_extract_fonts(library.get(), 0);
	std::unique_ptr<ASS_Renderer, decltype(api.ass_renderer_done)> renderer(api.ass_renderer_init(library.get()), api.ass_renderer_done);
	if (!renderer) return;
	api.ass_set_fonts(renderer.get(), nullptr, "Sans", 1, nullptr, true);
	api.ass_set_frame_size(renderer.get(), o.output_width, o.output_height);
	api.ass_set_storage_size(renderer.get(), o.storage_width, o.storage_height);
	std::unique_ptr<ASS_Track, decltype(api.ass_free_track)> track(nullptr, api.ass_free_track);
	int previous = -1;
	for (auto const& [key, items] : groups) {
		check_cancel();
		auto [id, time] = key;
		if (previous != id) {
			previous = id;
			auto const& row = rows[id];
			auto text = IsolatedInput(bytes, header, row);
			track.reset(api.ass_read_memory(library.get(), text.data(), text.size(), nullptr));
			if (track && (track->n_events != 1 || track->events[0].Start != row.start || track->events[0].Duration != row.end - row.start)) track.reset();
		}
		if (!track) {
			for (auto *s : items) Fail(*s, {.state = "render_failed", .reason = "event_mapping"});
			continue;
		}
		auto bound = Pixels(api.ass_render_frame(renderer.get(), track.get(), time, nullptr), o);
		for (auto *s : items) {
			s->logical.status = s->ink.status = {.state = "unsupported", .reason = "isolated_coverage_only"};
			s->coverage = bound;
			s->status = bound.status;
		}
	}
}

#ifdef WITH_KASANE
void ReadEvent(kasane_api const& api, kasane_frame *frame, uint32_t id, Options const& o, bool coverage, Sample& s) {
	kasane_node node{.size = sizeof(node)};
	if (api.event_layout(frame, id, &node) == KASANE_OK && node.kind == KASANE_NODE_EVENT && node.event_id == id) {
		s.lines = node.children.count;
		auto read = [&](kasane_node const& n, Bound& logical, Bound& ink) {
			auto box = [&](kasane_box b, bool before) { return Box(o, before, b.left, b.top, b.width, b.height); };
			if (o.logical) logical = (n.valid & KASANE_VALID_LOGICAL) ? box(n.logical, true) : Bound{.status = {.state = "empty", .reason = "no_layout"}};
			if (o.ink) ink = (n.valid & KASANE_VALID_INK) ? box(n.ink, false) : Bound{.status = {.state = "empty", .reason = "no_ink"}};
		};
		read(node, s.logical, s.ink);
		if (o.logical || o.ink) {
			for (uint32_t i = 0; i < node.children.count; ++i) {
				kasane_node line{.size = sizeof(line)};
				auto& bounds = s.line_bounds.emplace_back();
				if (api.node_at(frame, KASANE_NODE_LINE, node.children.first + i, &line) == KASANE_OK && line.kind == KASANE_NODE_LINE)
					read(line, bounds.logical, bounds.ink);
			}
		}
	}
	if (o.coverage && !coverage) s.coverage.status = {.state = "unsupported", .reason = "coverage_abi"};
#ifdef KASANE_CAP_EVENT_COVERAGE
	if (coverage) {
		kasane_event_coverage c{.size = sizeof(c)};
		if (api.event_coverage(frame, id, &c) == KASANE_OK && c.event_id == id) {
			if (c.state == KASANE_COVERAGE_EMPTY)
				s.coverage.status = empty;
			else if (c.state == KASANE_COVERAGE_NONEMPTY && c.x >= 0 && c.y >= 0 && c.width > 0 && c.height > 0 && c.x <= o.output_width - c.width && c.y <= o.output_height - c.height)
				s.coverage = Box(o, false, c.x, c.y, c.width, c.height);
		}
	}
#endif
	// Preserve usable layout on runtimes without the optional coverage API.
	if (o.coverage) s.status = s.coverage.status;
	if (o.logical) s.status = s.logical.status;
	if (o.ink) s.status = s.ink.status;
	if (s.logical.rect || s.ink.rect || s.coverage.rect) s.status = ok;
}

void Kasane(Options const& o, Groups const& groups, std::vector<char> const& bytes, size_t header, std::vector<SerializedDialogue> const& rows, std::function<void()> const& check_cancel) {
	auto runtime = kasane::Load();
	if (!runtime) return FailGroups(groups, {.state = "unavailable", .reason = "kasane_runtime"});
	if (!kasane::HasLayout(*runtime) || !runtime->event_at || !runtime->frame_info) return FailGroups(groups, {.state = "unsupported", .reason = "layout_abi"});
	bool coverage = false;
#ifdef KASANE_CAP_EVENT_COVERAGE
	coverage = o.coverage && kasane::HasCoverage(*runtime);
#endif
	if (!coverage && !o.logical && !o.ink) return FailGroups(groups, {.state = "unsupported", .reason = "coverage_abi"});
	std::vector<char> isolated;
	kasane::Session session(runtime);
	auto const& api = session.api;
	kasane_config config{.size = sizeof(config), .font_policy = KASANE_SYSTEM_FONTS};
	kasane_parse_options parse{.size = sizeof(parse), .format = KASANE_FORMAT_ASS};
	if (session.Initialize(&config) != KASANE_OK) return;
	kasane_track_info track{};
	std::optional<int> previous;
	std::vector<SerializedDialogue> single;
	bool mapped = false;
	for (auto const& [key, items] : groups) {
		check_cancel();
		if (previous != key.first) {
			previous = key.first;
			if (session.track) api.track_free(std::exchange(session.track, nullptr));
			// ABI 1.4 only supplies coverage for complete scenes. Use a single-event
			// track for isolation and keep it across all times requested for this ID.
			if (o.isolated) {
				single = {rows[key.first]};
				isolated = IsolatedInput(bytes, header, single.front());
				single.front().begin = header;
			}
			auto const& input = o.isolated ? isolated : bytes;
			auto const& mapping = o.isolated ? single : rows;
			track = {.size = sizeof(track)};
			mapped = api.read_memory(session.library, reinterpret_cast<uint8_t const *>(input.data()), input.size(), &parse, &session.track, nullptr) == KASANE_OK &&
					 api.track_info(session.track, &track) == KASANE_OK && track.play_width == o.play_width && track.play_height == o.play_height &&
					 track.event_count == mapping.size() && kasane::MatchesTrack(session, input, mapping);
		}
		if (!mapped) {
			for (auto *s : items) Fail(*s, {.state = "render_failed", .reason = "event_mapping"});
			continue;
		}
		std::vector<uint32_t> ids;
		ids.reserve(items.size());
		for (auto *s : items) ids.push_back(o.isolated ? 0 : s->event_id);
		kasane_request request{.size = sizeof(request), .time_ns = key.second * 1000000LL, .output_width = o.output_width, .output_height = o.output_height, .storage_width = o.storage_width, .storage_height = o.storage_height, .mode = KASANE_INDEPENDENT, .views = KASANE_VIEW_LAYOUT};
		kasane_frame *frame = nullptr;
		int status;
#ifdef KASANE_CAP_EVENT_COVERAGE
		if (coverage) {
			request.views |= KASANE_VIEW_PIXELS;
			kasane_coverage_options options{.size = sizeof(options), .threshold = 1, .event_count = static_cast<uint32_t>(ids.size()), .event_ids = ids.data()};
			status = api.render_frame_with_coverage(session.renderer, session.track, &request, &options, &frame, nullptr);
		}
		else
#endif
			status = api.render_frame(session.renderer, session.track, &request, &frame, nullptr);
		std::unique_ptr<kasane_frame, decltype(api.frame_release)> guard(frame, api.frame_release);
		if (status != KASANE_OK || !frame || !kasane::MatchesFrame(api, frame, track, request)) continue;
		for (auto *s : items) ReadEvent(api, frame, o.isolated ? 0 : s->event_id, o, coverage, *s);
	}
}
#endif
}

void Measure(AssFile const& file, Options& o, std::vector<Sample>& samples, std::function<void()> const& check_cancel) {
	check_cancel();
	auto canvas = Canvas(file, o);
	std::set<std::string_view> styles;
	for (auto const& style : file.Styles) styles.insert(style.name);
	std::map<int, AssDialogue const *> events;
	for (auto const& line : file.Events) events.emplace(line.Id, &line);
	std::vector<char> bytes;
	std::vector<SerializedDialogue> rows;
	auto header = SerializeSubtitleInput(file, -1, nullptr, bytes, &rows);
	std::map<int, int> ids;
	for (size_t i = 0; i < rows.size(); ++i) ids.emplace(rows[i].id, static_cast<int>(i));
	Groups groups;
	std::map<std::pair<int, int>, Sample *> distinct;
	std::vector<std::pair<Sample *, Sample *>> copies;
	for (auto& s : samples) {
		s = {.index = s.index, .video_ms = s.video_ms};
		auto const& line = *events.at(s.index);
		if (line.Comment) {
			Fail(s, {.state = "inactive", .reason = "comment"});
			continue;
		}
		auto id = ids.at(s.index);
		auto const& row = rows[id];
		if (s.video_ms < row.start || s.video_ms >= row.end) {
			Fail(s, {.state = "inactive", .reason = "outside_event"});
			continue;
		}
		if (!styles.contains(line.Style.get())) {
			Fail(s, {.state = "missing_context", .reason = "missing_style"});
			continue;
		}
		if (std::string_view(canvas.state) != "ok") {
			Fail(s, canvas);
			continue;
		}
		auto [it, inserted] = distinct.emplace(std::pair{id, s.video_ms}, &s);
		if (!inserted) {
			copies.emplace_back(&s, it->second);
			continue;
		}
		s.event_id = id;
		groups[{o.isolated ? id : -1, s.video_ms}].push_back(&s);
	}
	if (groups.empty()) return;
	if (o.external_fonts)
		FailGroups(groups, {.state = "unsupported", .reason = "font_environment"});
	else if (o.provider == "libass")
		Libass(o, groups, bytes, header, rows, check_cancel);
	else {
#ifdef WITH_KASANE
		Kasane(o, groups, bytes, header, rows, check_cancel);
#else
		FailGroups(groups, {.state = "unavailable", .reason = "kasane_not_built"});
#endif
	}
	check_cancel();
	for (auto [copy, source] : copies) *copy = *source;
}
}
