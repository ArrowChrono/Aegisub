#include "measure.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_style.h"
#include "../kasane_runtime.h"
#include "../libass_runtime.h"
#include "../subtitles_provider_input.h"
#include <libaegisub/icu.h>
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
	if (s.layout) s.layout->status = status;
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
			if (s->layout) s->layout->status = s->logical.status;
			s->coverage = bound;
			s->status = bound.status;
		}
	}
}

#ifdef WITH_KASANE
constexpr Status invalid_layout{.state = "render_failed", .reason = "invalid_layout"};
constexpr Status no_mapping{.state = "unsupported", .reason = "source_mapping"};
constexpr Status no_details{.state = "unsupported", .reason = "layout_details"};

bool ValidRange(kasane_range range) {
	return range.count <= INT32_MAX && range.first <= UINT32_MAX - range.count;
}

Bound NodeBox(Options const& o, kasane_node const& node, bool logical) {
	if (!(node.valid & (logical ? KASANE_VALID_LOGICAL : KASANE_VALID_INK)))
		return {.status = {.state = "empty", .reason = logical ? "no_layout" : "no_ink"}};
	auto const& b = logical ? node.logical : node.ink;
	return Box(o, logical, b.left, b.top, b.width, b.height);
}

bool ReadChild(kasane_api const& api, kasane_frame *frame, kasane_node const& parent, uint32_t offset, kasane_node& child) {
	auto index = parent.children.first + offset;
	return api.node_at(frame, parent.kind + 1, index, &child) == KASANE_OK && child.size == sizeof(child) &&
		child.kind == parent.kind + 1 && child.index == index && child.parent == parent.index &&
		child.event_id == parent.event_id && ValidRange(child.children);
}

struct LayoutSource {
	std::string_view text;
	size_t prefix = 0;
};

Status CheckSource(kasane::Session const& session, kasane_frame *frame, kasane_node const& event, LayoutSource& source) {
	auto const& api = session.api;
	kasane_layout layout{.size = sizeof(layout)};
	if (api.layout_info(frame, &layout) != KASANE_OK || layout.size != sizeof(layout)) return no_details;
	if (layout.format != KASANE_FORMAT_ASS || event.index >= layout.event_count) return invalid_layout;
	kasane_event row{.size = sizeof(row)};
	if (api.event_at(session.track, event.event_id, &row) != KASANE_OK || row.size != sizeof(row) ||
		row.event_id != event.event_id || !row.text.data) return invalid_layout;
	// MatchesTrack already checked the serialized Text field. It can include
	// an extradata prefix, but a lossy edit (e.g. stripped CR/LF) has no inverse.
	std::string_view serialized(row.text.data, row.text.length);
	if (!serialized.ends_with(source.text)) return no_mapping;
	source.prefix = serialized.size() - source.text.size();
	for (size_t i = 0; i < source.text.size();)
		if (agi::unicode::next(source.text, i) <= 0) return no_mapping;
	return ok;
}

Status ReadNode(kasane_api const& api, kasane_frame *frame, kasane_node const& node, LayoutSource const& source,
				Options const& o, LayoutNode& out) {
	out.logical = NodeBox(o, node, true);
	out.ink = NodeBox(o, node, false);
	if (std::string_view(out.logical.status.state) == "render_failed" || std::string_view(out.ink.status.state) == "render_failed") return invalid_layout;
	if (node.valid & KASANE_VALID_LOGICAL) {
		double sx = o.output ? static_cast<double>(o.output_width) / o.play_width : 1;
		double sy = o.output ? static_cast<double>(o.output_height) / o.play_height : 1;
		LayoutMetrics m{.advance = node.advance * sx, .ascent = node.ascent * sy, .descent = node.descent * sy, .baseline = node.baseline * sy};
		if (!std::isfinite(m.advance) || !std::isfinite(m.ascent) || !std::isfinite(m.descent) || !std::isfinite(m.baseline)) return invalid_layout;
		out.metrics = m;
	}
	if (!ValidRange(node.spans)) return invalid_layout;
	auto boundary = [&](size_t pos) { return pos == source.text.size() || !U8_IS_TRAIL(source.text[pos]); };
	for (uint32_t i = 0; i < node.spans.count; ++i) {
		kasane_span span{.size = sizeof(span)};
		if (api.span_at(frame, node.spans.first + i, &span) != KASANE_OK || span.size != sizeof(span)) return no_details;
		if (span.flags & ~(KASANE_SPAN_GENERATED | KASANE_SPAN_ESCAPE | KASANE_SPAN_BREAK | KASANE_SPAN_TRIMMED)) return no_mapping;
		if (span.flags & KASANE_SPAN_GENERATED) {
			if (node.content != KASANE_BACKGROUND) return no_mapping;
			continue;
		}
		if (node.content == KASANE_BACKGROUND || span.begin < source.prefix || span.begin >= span.end ||
			span.end - source.prefix > source.text.size()) return no_mapping;
		auto start = span.begin - source.prefix, end = span.end - source.prefix;
		if (!boundary(start) || !boundary(end)) return no_mapping;
		out.source_spans.push_back({.start = start, .length = end - start, .escape = (span.flags & KASANE_SPAN_ESCAPE) != 0,
			.line_break = (span.flags & KASANE_SPAN_BREAK) != 0, .trimmed = (span.flags & KASANE_SPAN_TRIMMED) != 0});
	}
	return ok;
}

Status ReadLine(kasane_api const& api, kasane_frame *frame, kasane_node const& line, LayoutSource const& source,
				Options const& o, Layout& layout) {
	auto& item = layout.lines.emplace_back();
	auto status = ReadNode(api, frame, line, source, o, item);
	if (std::string_view(status.state) != "ok") return status;
	// Breaks and trimmed spaces belong to the line alone. Every other
	// source span must agree with the runs before it can locate a range.
	size_t next = 0;
	auto skip_gaps = [&] {
		while (next < item.source_spans.size() && (item.source_spans[next].line_break || item.source_spans[next].trimmed)) ++next;
	};
	for (uint32_t i = 0; i < line.children.count; ++i) {
		kasane_node run{.size = sizeof(run)};
		if (!ReadChild(api, frame, line, i, run)) return invalid_layout;
		auto& result = layout.runs.emplace_back();
		result.line_index = static_cast<unsigned>(layout.lines.size());
		switch (run.content) {
			case KASANE_TEXT: result.content = "text"; break;
			case KASANE_DRAWING: result.content = "drawing"; break;
			case KASANE_BACKGROUND: result.content = "background"; break;
			default: return no_details;
		}
		if (run.content == KASANE_BACKGROUND) result.mapping = "generated";
		else if (run.mapping == KASANE_MAP_RUN) result.mapping = "run";
		else if (run.mapping == KASANE_MAP_CHARACTER) result.mapping = "character";
		else return no_mapping;
		status = ReadNode(api, frame, run, source, o, result.node);
		if (std::string_view(status.state) != "ok") return status;
		if (run.content != KASANE_BACKGROUND && result.node.source_spans.empty()) return no_mapping;
		for (auto const& span : result.node.source_spans) {
			skip_gaps();
			if (next >= item.source_spans.size() || item.source_spans[next++] != span) return no_mapping;
		}
	}
	skip_gaps();
	return next == item.source_spans.size() ? ok : no_mapping;
}

void ReadEvent(kasane::Session const& session, kasane_frame *frame, uint32_t id, Options const& o, bool coverage,
			   std::string_view text, Sample& s) {
	auto const& api = session.api;
	kasane_node node{.size = sizeof(node)};
	if (api.event_layout(frame, id, &node) == KASANE_OK && node.size == sizeof(node) && node.kind == KASANE_NODE_EVENT &&
		node.event_id == id && node.parent == UINT32_MAX && ValidRange(node.children)) {
		s.lines = node.children.count;
		if (o.logical) s.logical = NodeBox(o, node, true);
		if (o.ink) s.ink = NodeBox(o, node, false);
		LayoutSource source{.text = text};
		if (s.layout) s.layout->status = CheckSource(session, frame, node, source);
		if (o.logical || o.ink || s.layout) {
			for (uint32_t i = 0; i < node.children.count; ++i) {
				kasane_node line{.size = sizeof(line)};
				auto bounds = o.logical || o.ink ? &s.line_bounds.emplace_back() : nullptr;
				if (!ReadChild(api, frame, node, i, line)) {
					if (s.layout) s.layout->status = invalid_layout;
					continue;
				}
				if (o.logical) bounds->logical = NodeBox(o, line, true);
				if (o.ink) bounds->ink = NodeBox(o, line, false);
				if (s.layout && std::string_view(s.layout->status.state) == "ok")
					s.layout->status = ReadLine(api, frame, line, source, o, *s.layout);
			}
		}
		if (s.layout && std::string_view(s.layout->status.state) != "ok") *s.layout = {.status = s.layout->status};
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
	if (s.logical.rect || s.ink.rect || s.coverage.rect || (s.layout && std::string_view(s.layout->status.state) == "ok")) s.status = ok;
}

void Kasane(Options const& o, Groups const& groups, std::vector<char> const& bytes, size_t header, std::vector<SerializedDialogue> const& rows,
			std::map<int, AssDialogue const *> const& events, std::function<void()> const& check_cancel) {
	auto runtime = kasane::Load();
	if (!runtime) return FailGroups(groups, {.state = "unavailable", .reason = "kasane_runtime"});
	if (!kasane::HasLayout(*runtime) || !runtime->event_at || !runtime->frame_info) return FailGroups(groups, {.state = "unsupported", .reason = "layout_abi"});
	bool coverage = false;
#ifdef KASANE_CAP_EVENT_COVERAGE
	coverage = o.coverage && kasane::HasCoverage(*runtime);
#endif
	if (!coverage && !o.logical && !o.ink && !o.runs) return FailGroups(groups, {.state = "unsupported", .reason = "coverage_abi"});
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
		for (auto *s : items) {
			auto text = o.runs ? std::string_view(events.at(s->index)->Text.get()) : std::string_view{};
			ReadEvent(session, frame, o.isolated ? 0 : s->event_id, o, coverage, text, *s);
		}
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
		if (o.runs) s.layout.emplace();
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
		Kasane(o, groups, bytes, header, rows, events, check_cancel);
#else
		FailGroups(groups, {.state = "unavailable", .reason = "kasane_not_built"});
#endif
	}
	check_cancel();
	for (auto [copy, source] : copies) *copy = *source;
}
}
