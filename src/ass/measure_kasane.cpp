#include "measure_internal.h"
#include "../kasane_runtime.h"
#include "../geometry/drawing_ops.h"
#include "../translation_service.h"
#include <libaegisub/icu.h>
#include <cmath>
#include <stdexcept>
#include <utility>
namespace aegisub::measure {
#ifndef WITH_KASANE
Capabilities DescribeKasane() { return {.backend = Backend::Kasane}; }
std::unique_ptr<ProbeRenderer> KasaneProbe() { return {}; }
void Kasane(Options const&, Groups const& groups, SceneInput const&, CancelCheck const&, InspectionRequest const *) {
	FailGroups(groups, {.state = "unavailable", .reason = "kasane_not_built"});
}
#else
Capabilities DescribeKasane() {
	auto api = kasane::Load();
	Capabilities caps{.backend = Backend::Kasane};
	if (!api) return caps;
	caps.version = static_cast<int>((api->major << 16) | api->minor);
	caps.layout = kasane::HasLayout(*api);
	caps.mapping = caps.layout && api->event_at && api->frame_info;
	caps.source_spans = caps.mapping && api->span_at;
#ifdef KASANE_CAP_EVENT_COVERAGE
	caps.coverage = caps.glyphs = caps.mapping && kasane::HasCoverage(*api);
#endif
	return caps;
}
namespace {
using kasane::Session;
// Bind IDs only after checking the whole serialized track. A skipped empty
// Dialogue can shift every subsequent index, even between identical lines.
bool MatchesTrack(Session const& session, std::vector<char> const& bytes,
				  std::vector<SerializedDialogue> const& rows, std::stop_token const& stop) {
	for (uint32_t i = 0; i < rows.size(); ++i) {
		if (stop.stop_requested()) return false;
		auto const& row = rows[i];
		std::string_view text(bytes.data() + row.begin, row.length);
		for (int field = 0; field < 9; ++field) {
			auto comma = text.find(',');
			if (comma == text.npos) return false;
			text.remove_prefix(comma + 1);
		}
		kasane_event event{.size = sizeof(event)};
		if (session.api.event_at(session.track, i, &event) != KASANE_OK || event.size != sizeof(event) || event.event_id != i || !std::cmp_equal(event.readorder, i) ||
			event.layer != row.layer || event.start_ticks != row.start * 10000LL || event.end_ticks != row.end * 10000LL ||
			event.text.data == nullptr) {
			return false;
		}
		// Kasane 1.4 returns an empty Text for spaces and tabs alone. Trimming
		// around other content would invalidate source offsets.
		std::string_view parsed(event.text.data, event.text.length);
		if (text != parsed && (!parsed.empty() || text.find_first_not_of(" \t") != std::string_view::npos)) {
			return false;
		}
	}
	return true;
}

bool MatchesFrame(kasane_api const& api, kasane_frame *frame, kasane_track_info const& track, kasane_request const& request) {
	kasane_frame_info info{.size = sizeof(info)};
	return api.frame_info(frame, &info) == KASANE_OK && info.size == sizeof(info) && (info.valid & KASANE_VALID_STORAGE) &&
		   info.track_uid == track.track_uid && info.revision == track.revision &&
		   info.time_ns == request.time_ns && info.mode == request.mode && (info.views & request.views) == request.views &&
		   info.output_width == request.output_width && info.output_height == request.output_height &&
		   info.storage_width == request.storage_width && info.storage_height == request.storage_height;
}

#ifdef KASANE_CAP_EVENT_COVERAGE
bool ReadCoverage(kasane_api const& api, kasane_frame *frame, uint32_t id, unsigned threshold, Canvas output, bool mask, kasane_event_coverage& c) {
	if (api.event_coverage(frame, id, &c) != KASANE_OK || c.size != sizeof(c) || c.event_id != id || c.threshold != threshold) return false;
	if (c.state == KASANE_COVERAGE_EMPTY) return !c.data && !c.pixel_count;
	return c.state == KASANE_COVERAGE_NONEMPTY && c.x >= 0 && c.y >= 0 && c.width > 0 && c.height > 0 &&
		   c.x <= output.width - c.width && c.y <= output.height - c.height &&
		   c.pixel_count <= static_cast<uint64_t>(c.width) * c.height && (!mask || (c.data && c.pitch >= c.width));
}
void CopyMask(kasane_event_coverage const& c, InspectionQuery const& query, int width, int height, Inspection& result) {
	result.x = static_cast<int>(std::floor(query.x * width));
	result.y = static_cast<int>(std::floor(query.y * height));
	result.alpha = 0;
	if (c.state == KASANE_COVERAGE_EMPTY) return;
	result.left = c.x;
	result.top = c.y;
	result.width = c.width;
	result.height = c.height;
	result.pixels = c.pixel_count;
	result.mask.reserve(static_cast<size_t>(c.width) * c.height);
	for (int y = 0; y < c.height; ++y) {
		auto const *row = c.data + static_cast<size_t>(y) * c.pitch;
		result.mask.insert(result.mask.end(), row, row + c.width);
	}
	auto dx = result.x - c.x, dy = result.y - c.y;
	if (dx >= 0 && dy >= 0 && dx < c.width && dy < c.height) result.alpha = result.mask[static_cast<size_t>(dy) * c.width + dx];
}
#endif
bool Parse(Session& session, std::span<char const> input, kasane_track_info& track, size_t count, Canvas play) {
	auto const& api = session.api;
	if (session.track) api.track_free(std::exchange(session.track, nullptr));
	kasane_parse_options options{.size = sizeof(options), .format = KASANE_FORMAT_ASS};
	track = {.size = sizeof(track)};
	return api.read_memory(session.library, reinterpret_cast<uint8_t const *>(input.data()), input.size(), &options,
						   &session.track, nullptr) == KASANE_OK &&
		   session.track &&
		   api.track_info(session.track, &track) == KASANE_OK && track.size == sizeof(track) &&
		   track.format == KASANE_FORMAT_ASS && track.event_count == count &&
		   (!play.width || (track.play_width == play.width && track.play_height == play.height));
}
using Frame = std::unique_ptr<kasane_frame, decltype(kasane_api::frame_release)>;
struct FrameOptions {
	Canvas storage, output;
	std::span<uint32_t const> ids;
	bool mask = false;
	unsigned threshold = 1;
	bool isolate = false;
	bool paths = false;
};
Frame Render(Session& session, kasane_track_info const& track, int ms, FrameOptions const& options, Inspection *inspection = nullptr) {
	auto const& [storage, output, ids, mask, threshold, isolate, paths] = options;
	auto const& api = session.api;
	kasane_request request{.size = sizeof(request), .flags = isolate ? KASANE_ISOLATE_EVENT : 0u, .time_ns = ms * 1000000LL, .output_width = output.width, .output_height = output.height, .storage_width = storage.width, .storage_height = storage.height, .mode = KASANE_INDEPENDENT, .views = KASANE_VIEW_LAYOUT};
	if (paths) request.views |= KASANE_VIEW_PATHS;
	kasane_frame *frame = nullptr;
	int status;
#ifdef KASANE_CAP_EVENT_COVERAGE
	if (!ids.empty()) {
		request.views |= KASANE_VIEW_PIXELS;
		kasane_coverage_options coverage{.size = sizeof(coverage), .flags = mask ? KASANE_COVERAGE_MASK : 0u, .threshold = threshold, .event_count = static_cast<uint32_t>(ids.size()), .event_ids = ids.data()};
		status = api.render_frame_with_coverage(session.renderer, session.track, &request, &coverage, &frame, nullptr);
	}
	else
#endif
		status = api.render_frame(session.renderer, session.track, &request, &frame, nullptr);
	Frame guard(frame, api.frame_release);
	if (status != KASANE_OK) guard.reset();
	if (guard && api.frame_info && !MatchesFrame(api, frame, track, request)) {
		if (inspection) inspection->error = InspectionError::Geometry;
		guard.reset();
	}
	return guard;
}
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

bool ReadPath(kasane_api const& api, kasane_frame *frame, kasane_node const& unit, agi::ass::drawing::PathData& path) {
	using namespace agi::ass::drawing;
	auto range = unit.projected_path;
	if (!(unit.valid & KASANE_VALID_PATH) || !ValidRange(range) || !range.count) return false;
	auto point = [](kasane_point p) { return Point{.x = p.x, .y = p.y}; };
	auto valid = [](kasane_point p) { return std::isfinite(p.x) && std::isfinite(p.y); };
	bool open = false;
	for (uint32_t i = 0; i < range.count; ++i) {
		kasane_command c{.size = sizeof(c)};
		if (api.command_at(frame, range.first + i, &c) != KASANE_OK || c.size != sizeof(c)) return false;
		if (c.op != KASANE_CLOSE && !valid(c.end)) return false;
		if (!open && c.op != KASANE_MOVE) return false;
		switch (c.op) {
			case KASANE_MOVE:
				if (open) return false;
				path.commands.push_back({.verb = PathVerb::MoveTo, .p1 = point(c.end)});
				open = true;
				break;
			case KASANE_LINE: path.commands.push_back({.verb = PathVerb::LineTo, .p1 = point(c.end)}); break;
			case KASANE_CUBIC:
				if (!valid(c.control1) || !valid(c.control2)) return false;
				path.commands.push_back({.verb = PathVerb::CubicTo, .p1 = point(c.control1), .p2 = point(c.control2), .p3 = point(c.end)});
				break;
			case KASANE_CLOSE:
				path.commands.push_back({.verb = PathVerb::Close});
				open = false;
				break;
			default: return false;
		}
	}
	return !open;
}

Backdrop ReadBackdrop(kasane_api const& api, kasane_frame *frame, kasane_node const& event, Options const& o) {
	using namespace agi::ass::drawing;
	constexpr Status no_ink{.state = "empty", .reason = "no_ink"};
	constexpr Status collapsed{.state = "empty", .reason = "empty_backdrop"};
	bool glyphs = o.backdrop == BackdropKind::Glyphs;
	if (glyphs && !kasane::HasPaths(api)) return {.status = {.state = "unsupported", .reason = "paths_abi"}};
	std::vector<PathData> paths;
	for (uint32_t i = 0; i < event.children.count; ++i) {
		kasane_node line{.size = sizeof(line)};
		if (!ReadChild(api, frame, event, i, line)) return {.status = invalid_layout};
		for (uint32_t j = 0; j < line.children.count; ++j) {
			kasane_node run{.size = sizeof(run)};
			if (!ReadChild(api, frame, line, j, run)) return {.status = invalid_layout};
			if (run.content != KASANE_TEXT) return {.status = {.state = "unsupported", .reason = "non_text_run"}};
			if (!glyphs || !(run.valid & KASANE_VALID_INK)) continue;
			if (!run.children.count) return {.status = no_details};
			for (uint32_t k = 0; k < run.children.count; ++k) {
				kasane_node unit{.size = sizeof(unit)};
				if (!ReadChild(api, frame, run, k, unit)) return {.status = invalid_layout};
				if (!(unit.valid & KASANE_VALID_INK)) continue;
				if (!ReadPath(api, frame, unit, paths.emplace_back())) return {.status = {.state = "render_failed", .reason = "invalid_path"}};
			}
		}
	}
	auto ink = NodeBox(o, event, false);
	if (!ink.rect) return {.status = ink.status};
	PathData path;
	if (glyphs) {
		if (paths.empty()) return {.status = no_ink};
		path = drawing::Combine(paths, drawing::Operation::Union);
		path = drawing::Offset(path, o.padding);
	}
	else {
		auto const& b = event.ink;
		double w = b.width + 2 * o.padding, h = b.height + 2 * o.padding;
		if (w <= 0 || h <= 0) return {.status = collapsed};
		path = TransformPath(drawing::MakeShape({.width = w, .height = h}), {.dx = b.left - o.padding, .dy = b.top - o.padding});
	}
	// Offset in the reference output before mapping each axis back to PlayRes.
	if (!o.output) {
		double sx = static_cast<double>(o.play_width) / o.output_width;
		double sy = static_cast<double>(o.play_height) / o.output_height;
		path = TransformPath(std::move(path), {.m11 = sx, .m22 = sy});
	}
	auto result = SerializeAssFilled(path);
	if (result.empty()) return {.status = collapsed};
	return {.status = ok, .path = std::move(result)};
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
	if (!o.runs) return ok;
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
		out.source_spans.push_back({.start = start, .length = end - start, .escape = (span.flags & KASANE_SPAN_ESCAPE) != 0, .line_break = (span.flags & KASANE_SPAN_BREAK) != 0, .trimmed = (span.flags & KASANE_SPAN_TRIMMED) != 0});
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
		if (run.content == KASANE_BACKGROUND)
			result.mapping = "generated";
		else if (run.mapping == KASANE_MAP_RUN)
			result.mapping = "run";
		else if (run.mapping == KASANE_MAP_CHARACTER)
			result.mapping = "character";
		else
			return no_mapping;
		status = ReadNode(api, frame, run, source, o, result.node);
		if (std::string_view(status.state) != "ok") return status;
		if (!o.runs) {
			result.font_valid = (run.valid & KASANE_VALID_FONT) != 0;
			if (run.text.data) result.text.assign(run.text.data, run.text.length);
			continue;
		}
		if (run.content != KASANE_BACKGROUND && result.node.source_spans.empty()) return no_mapping;
		for (auto const& span : result.node.source_spans) {
			skip_gaps();
			if (next >= item.source_spans.size() || item.source_spans[next++] != span) return no_mapping;
		}
	}
	skip_gaps();
	return next == item.source_spans.size() ? ok : no_mapping;
}

bool EventNode(kasane_api const& api, kasane_frame *frame, uint32_t id, kasane_node& node) {
	return api.event_layout(frame, id, &node) == KASANE_OK && node.size == sizeof(node) && node.kind == KASANE_NODE_EVENT &&
		   node.event_id == id && node.parent == UINT32_MAX && ValidRange(node.children);
}
void ReadEvent(kasane::Session const& session, kasane_frame *frame, uint32_t id, Options const& o, bool coverage,
			   std::string_view text, Sample& s, InspectionRequest const *inspection) {
	auto result = inspection ? &inspection->result : nullptr;
	auto const& api = session.api;
	kasane_node node{.size = sizeof(node)};
	if (EventNode(api, frame, id, node)) {
		if (result) {
			if (!std::isfinite(node.anchor.x) || !std::isfinite(node.anchor.y)) return;
			result->error = InspectionError::None;
			result->lines = node.children.count;
			result->anchor_x = node.anchor.x;
			result->anchor_y = node.anchor.y;
			auto box = [](kasane_box b) { return Inspection::Box{.x = b.left, .y = b.top, .width = b.width, .height = b.height}; };
			if (node.valid & KASANE_VALID_LOGICAL) result->logical = box(node.logical);
			if (node.valid & KASANE_VALID_INK) result->ink = box(node.ink);
		}
		s.lines = node.children.count;
		if (s.backdrop) {
			try {
				s.backdrop = ReadBackdrop(api, frame, node, o);
			}
			catch (std::invalid_argument const&) {
				// PathOps can reject geometry outside its precision budget.
				s.backdrop->status = {.state = "render_failed", .reason = "backdrop_geometry"};
			}
		}
		if (o.logical) s.logical = NodeBox(o, node, true);
		if (o.ink) s.ink = NodeBox(o, node, false);
		LayoutSource source{.text = text};
		if (s.layout) s.layout->status = api.span_at ? CheckSource(session, frame, node, source) : no_details;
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
#ifdef KASANE_CAP_EVENT_COVERAGE
	if (coverage) {
		kasane_event_coverage c{.size = sizeof(c)};
		if (ReadCoverage(api, frame, id, inspection ? inspection->query.threshold : 1, {.width = o.output_width, .height = o.output_height}, inspection != nullptr, c)) {
			if (inspection) CopyMask(c, inspection->query, o.output_width, o.output_height, inspection->result);
			s.coverage = c.state == KASANE_COVERAGE_EMPTY ? Bound{.status = empty} : Box(o, false, c.x, c.y, c.width, c.height);
		}
		else if (result)
			result->error = InspectionError::Coverage;
	}
#endif
	// Preserve usable layout on runtimes without the optional coverage API.
	if (s.backdrop) s.status = s.backdrop->status;
	if (o.coverage) s.status = s.coverage.status;
	if (o.logical) s.status = s.logical.status;
	if (o.ink) s.status = s.ink.status;
	if (s.logical.rect || s.ink.rect || s.coverage.rect || (s.backdrop && !s.backdrop->path.empty()) ||
		(s.layout && std::string_view(s.layout->status.state) == "ok")) s.status = ok;
}

struct Probe final : ProbeRenderer {
	Session session;
	explicit Probe(kasane::Runtime runtime) : session(std::move(runtime)) {}
	std::vector<Layout> Lines(std::string_view script, Canvas play, int ms, size_t count) override {
		kasane_track_info track{};
		if (!Parse(session, script, track, count, play)) return {};
		auto frame = Render(session, track, ms, {.storage = play, .output = play, .isolate = count == 1});
		kasane_layout info{.size = sizeof(info)};
		auto const& api = session.api;
		if (!frame || api.layout_info(frame.get(), &info) != KASANE_OK || info.size != sizeof(info) || info.event_count != count || info.format != KASANE_FORMAT_ASS) return {};
		Options options{.coverage = false, .output_width = play.width, .output_height = play.height, .play_width = play.width, .play_height = play.height};
		std::vector<Layout> layouts(count);
		for (uint32_t id = 0; id < count; ++id) {
			kasane_node event{.size = sizeof(event)}, line{.size = sizeof(line)};
			if (!EventNode(api, frame.get(), id, event) || event.children.count != 1 || !ReadChild(api, frame.get(), event, 0, line)) return {};
			auto& layout = layouts[id];
			layout.status = ReadLine(api, frame.get(), line, {}, options, layout);
			if (std::string_view(layout.status.state) != "ok") return {};
		}
		return layouts;
	}
	InkMetrics Glyph(std::string& script, Environment const& env, bool mask) override {
#ifdef KASANE_CAP_EVENT_COVERAGE
		kasane_track_info track{};
		auto const& api = session.api;
		if (kasane::HasCoverage(api) && api.event_at && api.frame_info && Parse(session, script, track, 1, env.play)) {
			kasane_event event{.size = sizeof(event)};
			if (api.event_at(session.track, 0, &event) != KASANE_OK || event.size != sizeof(event) || event.event_id != 0 || event.readorder != 0 || event.start_ticks != 0 || event.end_ticks != 10000000) throw std::invalid_argument(_("Failed to read measurement script."));
			// ABI 1.4 requires a complete track, even for a single glyph sample.
			constexpr uint32_t id = 0;
			auto frame = Render(session, track, 500, {.storage = env.storage, .output = env.output, .ids = {&id, 1}, .mask = true, .threshold = 32});
			kasane_event_coverage c{.size = sizeof(c)};
			if (frame && ReadCoverage(api, frame.get(), id, 32, env.output, true, c)) {
				if (c.state == KASANE_COVERAGE_EMPTY) return {};
				Plane plane{.x = c.x, .y = c.y, .width = c.width, .height = c.height, .pitch = c.pitch, .data = c.data};
				return Crop({&plane, 1}, env.output, mask);
			}
		}
#endif
		throw std::invalid_argument(_("Failed to read measurement script."));
	}
};
}
std::unique_ptr<ProbeRenderer> KasaneProbe() {
	auto runtime = kasane::Load();
	if (!runtime || !kasane::HasLayout(*runtime)) return {};
	auto probe = std::make_unique<Probe>(std::move(runtime));
	kasane_config config{.size = sizeof(config), .font_policy = KASANE_SYSTEM_FONTS};
	if (probe->session.Initialize(&config) != KASANE_OK) return {};
	return probe;
}
void Kasane(Options const& o, Groups const& groups, SceneInput const& scene, CancelCheck const& check_cancel, InspectionRequest const *inspection) {
	auto result = inspection ? &inspection->result : nullptr;
	auto stop = inspection ? inspection->stop : std::stop_token{};
	auto const& rows = scene.rows;
	auto runtime = kasane::Load();
	if (!runtime) return FailGroups(groups, {.state = "unavailable", .reason = "kasane_runtime"});
	if (!kasane::HasLayout(*runtime) || !runtime->event_at || !runtime->frame_info) return FailGroups(groups, {.state = "unsupported", .reason = "layout_abi"});
	bool coverage = false;
#ifdef KASANE_CAP_EVENT_COVERAGE
	coverage = o.coverage && kasane::HasCoverage(*runtime);
#endif
	if (!result && !coverage && !o.logical && !o.ink && !o.runs && o.backdrop == BackdropKind::None) return FailGroups(groups, {.state = "unsupported", .reason = "coverage_abi"});
	std::vector<char> isolated;
	kasane::Session session(runtime);
	kasane_config config{.size = sizeof(config), .font_policy = KASANE_SYSTEM_FONTS};
	if (session.Initialize(&config) != KASANE_OK) return;
	kasane_track_info track{};
	std::optional<int> previous;
	std::vector<SerializedDialogue> single;
	bool mapped = false;
	for (auto const& [key, items] : groups) {
		check_cancel();
		if (previous != key.first) {
			previous = key.first;
			// ABI 1.4 only supplies coverage for complete scenes. Use a single-event
			// track for isolation and keep it across all times requested for this ID.
			if (o.isolated) {
				single = {rows[key.first]};
				isolated = scene.Isolate(single.front());
				single.front().begin = scene.header;
			}
			auto const& input = o.isolated ? isolated : scene.bytes;
			auto const& mapping = o.isolated ? single : rows;
			mapped = Parse(session, input, track, mapping.size(), {.width = o.play_width, .height = o.play_height}) && MatchesTrack(session, input, mapping, stop);
		}
		if (!mapped) {
			if (result) result->error = InspectionError::Mapping;
			for (auto *s : items) Fail(*s, {.state = "render_failed", .reason = "event_mapping"});
			continue;
		}
		if (stop.stop_requested()) return;
		std::vector<uint32_t> ids;
		if (coverage) {
			ids.reserve(items.size());
			for (auto *s : items) ids.push_back(o.isolated ? 0 : s->event_id);
		}
		FrameOptions options{.storage = {.width = o.storage_width, .height = o.storage_height}, .output = {.width = o.output_width, .height = o.output_height}, .ids = ids};
		options.paths = o.backdrop == BackdropKind::Glyphs && kasane::HasPaths(*runtime);
		if (inspection) {
			options.mask = inspection->query.mask;
			options.threshold = inspection->query.threshold;
		}
		auto frame = Render(session, track, key.second, options, result);
		// A failed CPU coverage pass must not discard independently requested layout.
		if (!frame && coverage && (o.logical || o.ink || o.runs || o.backdrop != BackdropKind::None)) {
			check_cancel();
			options.ids = {};
			frame = Render(session, track, key.second, options);
		}
		if (!frame || stop.stop_requested()) continue;
		for (auto *s : items) {
			auto text = o.runs ? scene.originals.at(s->index) : std::string_view{};
			if (o.coverage && !coverage) s->coverage.status = {.state = "unsupported", .reason = "coverage_abi"};
			ReadEvent(session, frame.get(), o.isolated ? 0 : s->event_id, o, !options.ids.empty(), text, *s, inspection);
		}
	}
}
#endif
}
