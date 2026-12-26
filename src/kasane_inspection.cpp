#include "kasane_inspection.h"
#include "kasane_runtime.h"
#include "subtitles_provider_input.h"
#include <cmath>
#include <string_view>
#include <utility>

namespace aegisub::kasane {
#ifdef WITH_KASANE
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
		if (session.api.event_at(session.track, i, &event) != KASANE_OK || event.event_id != i || !std::cmp_equal(event.readorder, i) ||
			event.layer != row.layer || event.start_ticks != row.start * 10000LL || event.end_ticks != row.end * 10000LL ||
			!event.text.data || text != std::string_view(event.text.data, event.text.length)) return false;
	}
	return true;
}

bool MatchesFrame(kasane_api const& api, kasane_frame *frame, kasane_track_info const& track, kasane_request const& request) {
	kasane_frame_info info{.size = sizeof(info)};
	return api.frame_info(frame, &info) == KASANE_OK && (info.valid & KASANE_VALID_STORAGE) &&
		   info.track_uid == track.track_uid && info.revision == track.revision &&
		   info.time_ns == request.time_ns && info.mode == request.mode && (info.views & request.views) == request.views &&
		   info.output_width == request.output_width && info.output_height == request.output_height &&
		   info.storage_width == request.storage_width && info.storage_height == request.storage_height;
}
namespace {
#ifdef KASANE_CAP_EVENT_COVERAGE
bool CopyMask(kasane_api const& api, kasane_frame *frame, InspectionQuery const& query, int width, int height, Inspection& result) {
	kasane_event_coverage c{.size = sizeof(c)};
	if (api.event_coverage(frame, result.event, &c) != KASANE_OK || c.event_id != result.event || c.threshold != query.threshold) return false;
	result.x = static_cast<int>(std::floor(query.x * width));
	result.y = static_cast<int>(std::floor(query.y * height));
	result.alpha = 0;
	if (c.state == KASANE_COVERAGE_EMPTY) return true;
	if (c.state != KASANE_COVERAGE_NONEMPTY || !c.data ||
		c.width <= 0 || c.height <= 0 || c.pitch < c.width ||
		c.x < 0 || c.y < 0 || c.x > width - c.width || c.y > height - c.height) return false;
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
	return true;
}
#endif
}
#endif

Inspection Inspect(AssFile const& file, int filter, agi::vfr::Framerate const *fps, std::vector<char> const& expected,
				   int ms, int width, int height, InspectionQuery const& query, std::stop_token const& stop) {
	using Error = InspectionError;
	if (width <= 0 || height <= 0 || !(query.x >= 0 && query.x < 1 && query.y >= 0 && query.y < 1)) return {.error = Error::Geometry};
	std::vector<char> bytes;
	std::vector<SerializedDialogue> rows;
	SerializeSubtitleInput(file, filter, fps, bytes, &rows);
	if (stop.stop_requested() || (filter >= 0 && filter != ms) || bytes.empty() || bytes != expected) return {.error = Error::Snapshot};
#ifndef WITH_KASANE
	return {.error = Error::Layout};
#else
	auto runtime = Load();
	if (!runtime || !HasLayout(*runtime) || !runtime->frame_info || !runtime->event_at) return {.error = Error::Layout};
#ifdef KASANE_CAP_EVENT_COVERAGE
	if (query.mask && !HasCoverage(*runtime)) return {.error = Error::Coverage};
#else
	if (query.mask) return {.error = Error::Coverage};
#endif
	Session session(std::move(runtime));
	auto const& api = session.api;
	kasane_config config{.size = sizeof(config), .font_policy = KASANE_SYSTEM_FONTS};
	kasane_parse_options options{.size = sizeof(options), .format = KASANE_FORMAT_ASS};
	if (session.Initialize(&config) != KASANE_OK ||
		api.read_memory(session.library, reinterpret_cast<uint8_t const *>(bytes.data()), bytes.size(), &options, &session.track, nullptr) != KASANE_OK) return {};
	kasane_track_info track{.size = sizeof(track)};
	if (api.track_info(session.track, &track) != KASANE_OK || track.event_count != rows.size()) return {.error = Error::Mapping};
	if (!MatchesTrack(session, bytes, rows, stop)) return {.error = Error::Mapping};
	std::optional<uint32_t> id;
	for (uint32_t i = 0; i < rows.size(); ++i) {
		auto const& row = rows[i];
		if (row.id != query.id) continue;
		if (id || ms < row.start || ms >= row.end) return {.error = Error::Mapping};
		id = i;
	}
	if (!id || stop.stop_requested()) return {.error = Error::Mapping};
	kasane_request request{.size = sizeof(request), .time_ns = ms * 1000000LL, .output_width = width, .output_height = height, .storage_width = width, .storage_height = height, .mode = KASANE_INDEPENDENT, .views = KASANE_VIEW_LAYOUT};
	kasane_frame *frame = nullptr;
	int status;
#ifdef KASANE_CAP_EVENT_COVERAGE
	if (query.mask) {
		request.views |= KASANE_VIEW_PIXELS;
		kasane_coverage_options coverage{.size = sizeof(coverage), .flags = KASANE_COVERAGE_MASK, .threshold = query.threshold, .event_count = 1, .event_ids = &*id};
		status = api.render_frame_with_coverage(session.renderer, session.track, &request, &coverage, &frame, nullptr);
	}
	else
#endif
		status = api.render_frame(session.renderer, session.track, &request, &frame, nullptr);
	std::unique_ptr<kasane_frame, decltype(api.frame_release)> guard(frame, api.frame_release);
	if (status != KASANE_OK || !frame || stop.stop_requested()) return {};
	if (!MatchesFrame(api, frame, track, request)) return {.error = Error::Geometry};
	kasane_node node{.size = sizeof(node)};
	if (api.event_layout(frame, *id, &node) != KASANE_OK || node.kind != KASANE_NODE_EVENT || node.event_id != *id) return {};
	Inspection result{.error = Error::None, .single_frame = filter >= 0, .event = *id, .lines = node.children.count, .anchor_x = node.anchor.x, .anchor_y = node.anchor.y};
	auto box = [](kasane_box b) { return Inspection::Box{.x = b.left, .y = b.top, .width = b.width, .height = b.height}; };
	if (node.valid & KASANE_VALID_LOGICAL) result.logical = box(node.logical);
	if (node.valid & KASANE_VALID_INK) result.ink = box(node.ink);
#ifdef KASANE_CAP_EVENT_COVERAGE
	if (query.mask && !CopyMask(api, frame, query, width, height, result)) return {.error = Error::Coverage};
#endif
	return result;
#endif
}
}
