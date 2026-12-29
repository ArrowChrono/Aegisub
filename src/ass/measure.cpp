#include "measure_internal.h"
#include "../ass_dialogue.h"
#include "../ass_attachment.h"
#include "../ass_file.h"
#include "../ass_style.h"
#include "../font_family_catalog_cache.h"
#include "../translation_service.h"
#include "../transient_font_set.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>
#include <set>
#include <stdexcept>

namespace aegisub::measure {
AssMeasurementService::AssMeasurementService(Backend selected) : backend(selected) {}
AssMeasurementService::~AssMeasurementService() = default;
Capabilities AssMeasurementService::Describe(Backend selected) {
	return selected == Backend::Kasane ? DescribeKasane() : DescribeLibass();
}
uint64_t AssMeasurementService::FontGeneration() { return font_family_catalog_cache::GetGeneration(); }
bool AssMeasurementService::HasExternalFonts(AssFile const& file) {
	auto fonts = file.GetTransientFonts();
	return (fonts && !fonts->empty()) || std::ranges::any_of(file.Attachments, [](AssAttachment const& item) {
		return item.Group() == AssEntryGroup::FONT;
	});
}
void Fail(Sample& s, Status status) {
	s.status = s.logical.status = s.ink.status = s.coverage.status = status;
	if (s.layout) s.layout->status = status;
	if (s.backdrop) s.backdrop->status = status;
}

static Status ResolveCanvas(AssFile const& file, Options& o) {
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
void FailGroups(Groups const& groups, Status status) {
	for (auto const& group : groups)
		for (auto *s : group.second) Fail(*s, status);
}

std::vector<char> SceneInput::Isolate(SerializedDialogue const& row) const {
	std::vector<char> input(bytes.data(), bytes.data() + header);
	input.insert(input.end(), bytes.data() + row.begin, bytes.data() + row.begin + row.length + 1);
	return input;
}

Options AssMeasurementService::MeasureBatch(AssFile const& file, Options o, std::vector<Sample>& samples, std::function<void()> const& check_cancel) const {
	check_cancel();
	auto canvas = ResolveCanvas(file, o);
	o.external_fonts = o.external_fonts || HasExternalFonts(file);
	std::set<std::string_view> styles;
	for (auto const& style : file.Styles) styles.insert(style.name);
	std::map<int, AssDialogue const *> events;
	for (auto const& line : file.Events) events.emplace(line.Id, &line);
	SceneInput scene;
	auto& rows = scene.rows;
	scene.header = SerializeSubtitleInput(file, -1, nullptr, scene.bytes, &rows);
	std::map<int, int> ids;
	for (size_t i = 0; i < rows.size(); ++i) ids.emplace(rows[i].id, static_cast<int>(i));
	Groups groups;
	std::map<std::pair<int, int>, Sample *> distinct;
	std::vector<std::pair<Sample *, Sample *>> copies;
	for (auto& s : samples) {
		s = {.index = s.index, .video_ms = s.video_ms};
		if (o.runs) s.layout.emplace();
		if (o.backdrop != BackdropKind::None) s.backdrop.emplace();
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
		if (o.runs) scene.originals.emplace(s.index, line.Text.get());
		groups[{o.isolated ? id : -1, s.video_ms}].push_back(&s);
	}
	if (groups.empty()) return o;
	if (o.external_fonts)
		FailGroups(groups, {.state = "unsupported", .reason = "font_environment"});
	else if (backend == Backend::Libass)
		Libass(o, groups, scene, check_cancel);
	else
		Kasane(o, groups, scene, check_cancel);
	check_cancel();
	for (auto [copy, source] : copies) *copy = *source;
	return o;
}
std::vector<Layout> AssMeasurementService::MeasureLines(std::string_view script, Canvas play, int ms, size_t count) {
	if (backend != Backend::Kasane) return {};
	if (!renderer) renderer = KasaneProbe();
	return renderer ? renderer->Lines(script, play, ms, count) : std::vector<Layout>{};
}
InkMetrics AssMeasurementService::MeasureGlyphs(Environment const& env, AssStyle style, std::string const& text, bool mask) {
	if (backend != env.backend) throw std::invalid_argument(_("Invalid measurement backend."));
	if (env.external_fonts || (env.fonts && !env.fonts->empty())) throw std::invalid_argument(_("Transient and system font ownership cannot be distinguished."));
	if (!renderer) renderer = backend == Backend::Kasane ? KasaneProbe() : LibassProbe();
	if (!renderer) throw std::invalid_argument(_("Cannot initialize the measurement renderer."));
	style.name = "Probe";
	style.angle = 0;
	style.borderstyle = 1;
	style.outline_w = style.shadow_w = 0;
	style.underline = style.strikeout = false;
	style.primary.a = 0;
	style.alignment = 5;
	style.Margin = {};
	style.UpdateData();
	auto dims = [](std::string const& prefix, Canvas c) {
		return prefix + "X: " + std::to_string(c.width) + "\n" + prefix + "Y: " + std::to_string(c.height) + "\n";
	};
	auto script = "[Script Info]\nScriptType: v4.00+\n" + dims("PlayRes", env.play) +
				  dims("LayoutRes", env.layout) + "[V4+ Styles]\n" + style.GetEntryData() +
				  "\n[Events]\nDialogue: 0,0:00:00.00,0:00:01.00,Probe,,0,0,0,,{\\an5\\pos(" +
				  std::to_string(env.play.width / 2) + "," + std::to_string(env.play.height / 2) +
				  R"()\bord0\shad0\blur0\be0\u0\s0\q2})" + text + "\n";
	return renderer->Glyph(script, env, mask);
}
InkMetrics Crop(std::span<const Plane> images, Canvas output, bool mask) {
	auto [w, h] = output;
	int top = h, bottom = -1, left = w, right = -1;
	for (auto const& image : images) {
		for (int y = 0; y < image.height; ++y)
			for (int x = 0; x < image.width; ++x) {
				if (image.data[static_cast<size_t>(y) * image.pitch + x] < 32) continue;
				int px = image.x + x, py = image.y + y;
				if (px < 3 || py < 3 || px >= w - 3 || py >= h - 3) return {.width = -1, .height = -1};
				left = std::min(left, px);
				right = std::max(right, px);
				top = std::min(top, py);
				bottom = std::max(bottom, py);
			}
	}
	if (bottom < top) return {};
	int height = bottom - top + 1;
	if (!mask) return {.width = right - left + 1, .height = height, .left = left, .top = top};

	// Size search only needs the span. Composite the cropped mask once
	// for explicit observations so overlapping fragments count only once.
	int width = right - left + 1;
	std::vector<unsigned char> coverage(width * height);
	for (auto const& image : images) {
		for (int y = std::max(top, image.y); y <= std::min(bottom, image.y + image.height - 1); ++y)
			for (int x = std::max(left, image.x); x <= std::min(right, image.x + image.width - 1); ++x) {
				auto a = image.data[static_cast<size_t>(y - image.y) * image.pitch + x - image.x];
				auto& pixel = coverage[(y - top) * width + x - left];
				pixel = static_cast<unsigned char>(a + pixel * (255 - a) / 255);
			}
	}
	auto sum = std::accumulate(coverage.begin(), coverage.end(), uint64_t{});
	return {.width = width, .height = height, .area = sum / 255., .density = sum / (255. * width * height), .coverage = std::move(coverage), .left = left, .top = top};
}
Inspection AssMeasurementService::Inspect(AssFile const& file, int filter, agi::vfr::Framerate const *fps, std::vector<char> const& expected,
										  int ms, int width, int height, InspectionQuery const& query, std::stop_token const& stop) {
	using Error = InspectionError;
	if (width <= 0 || height <= 0 || !(query.x >= 0 && query.x < 1 && query.y >= 0 && query.y < 1)) return {.error = Error::Geometry};
	SceneInput scene;
	auto& rows = scene.rows;
	auto& bytes = scene.bytes;
	scene.header = SerializeSubtitleInput(file, filter, fps, bytes, &rows);
	if (stop.stop_requested() || (filter >= 0 && filter != ms) || bytes.empty() || bytes != expected) return {.error = Error::Snapshot};
	auto caps = Describe(Backend::Kasane);
	if (!caps.mapping) return {.error = Error::Layout};
	if (query.mask && (!caps.coverage || !query.threshold || query.threshold > 255)) return {.error = Error::Coverage};
	std::optional<uint32_t> id;
	for (uint32_t i = 0; i < rows.size(); ++i) {
		auto const& row = rows[i];
		if (row.id != query.id) continue;
		if (id || ms < row.start || ms >= row.end) return {.error = Error::Mapping};
		id = i;
	}
	if (!id || stop.stop_requested()) return {.error = Error::Mapping};
	Options options{.output = true, .coverage = query.mask, .output_width = width, .output_height = height, .storage_width = width, .storage_height = height};
	Sample sample{.index = query.id, .video_ms = ms, .event_id = static_cast<int>(*id)};
	Inspection result{.single_frame = filter >= 0, .event = *id};
	InspectionRequest request{.query = query, .result = result, .stop = stop};
	Kasane(options, {{{-1, ms}, {&sample}}}, scene, [] {}, &request);
	return result;
}
}
