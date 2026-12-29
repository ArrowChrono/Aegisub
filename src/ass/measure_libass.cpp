#include "measure_internal.h"
#include "../libass_runtime.h"
#include "../translation_service.h"
#include <algorithm>
#include <stdexcept>
namespace aegisub::measure {
Capabilities DescribeLibass() {
	if (!libass::runtime::IsAvailable()) return {.backend = Backend::Libass};
	return {.backend = Backend::Libass, .version = libass::runtime::GetLoadedVersion(), .coverage = true, .glyphs = true};
}
namespace {
struct Renderer final : ProbeRenderer {
	libass::runtime::Api const& api = libass::runtime::GetApi();
	std::unique_ptr<ASS_Library, decltype(api.ass_library_done)> library{api.ass_library_init(), api.ass_library_done};
	std::unique_ptr<ASS_Renderer, decltype(api.ass_renderer_done)> renderer{nullptr, api.ass_renderer_done};

	explicit Renderer(bool glyph) {
		if (!library) return;
		api.ass_set_extract_fonts(library.get(), 0);
		renderer.reset(api.ass_renderer_init(library.get()));
		if (!renderer) return;
		if (glyph) api.ass_set_font_scale(renderer.get(), 1.0);
		api.ass_set_fonts(renderer.get(), nullptr, glyph ? "Arial" : "Sans", 1, nullptr, true);
	}
	void Configure(Canvas storage, Canvas output) {
		api.ass_set_frame_size(renderer.get(), output.width, output.height);
		api.ass_set_storage_size(renderer.get(), storage.width, storage.height);
	}
	InkMetrics Glyph(std::string& script, Environment const& env, bool mask) override {
		Configure(env.storage, env.output);
		std::unique_ptr<ASS_Track, decltype(api.ass_free_track)> track(api.ass_read_memory(library.get(), script.data(), script.size(), nullptr), api.ass_free_track);
		if (!track || track->n_events != 1) throw std::invalid_argument(_("Failed to read measurement script."));
		std::vector<Plane> planes;
		for (auto p = api.ass_render_frame(renderer.get(), track.get(), 500, nullptr); p; p = p->next) {
			if (p->type != ASS_Image::IMAGE_TYPE_CHARACTER || p->w <= 0 || p->h <= 0) continue;
			if (!p->bitmap || p->stride < p->w) throw std::invalid_argument(_("Failed to read measurement script."));
			planes.push_back({.x = p->dst_x, .y = p->dst_y, .width = p->w, .height = p->h, .pitch = p->stride, .data = p->bitmap});
		}
		return Crop(planes, env.output, mask);
	}
};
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

}
std::unique_ptr<ProbeRenderer> LibassProbe() {
	auto state = std::make_unique<Renderer>(true);
	if (!state->renderer) return {};
	return state;
}
void Libass(Options const& o, Groups const& groups, SceneInput const& scene, CancelCheck const& check_cancel) {
	if (!o.isolated || !o.coverage) return FailGroups(groups, {.state = "unsupported", .reason = "isolated_coverage_only"});
	if (!libass::runtime::IsAvailable()) return FailGroups(groups, {.state = "unavailable", .reason = "libass_runtime"});
	Renderer state(false);
	if (!state.renderer) return;
	state.Configure({.width = o.storage_width, .height = o.storage_height}, {.width = o.output_width, .height = o.output_height});
	auto const& api = state.api;
	std::unique_ptr<ASS_Track, decltype(api.ass_free_track)> track(nullptr, api.ass_free_track);
	int previous = -1;
	for (auto const& [key, items] : groups) {
		check_cancel();
		auto [id, time] = key;
		if (previous != id) {
			previous = id;
			auto const& row = scene.rows[id];
			auto text = scene.Isolate(row);
			track.reset(api.ass_read_memory(state.library.get(), text.data(), text.size(), nullptr));
			if (track && (track->n_events != 1 || track->events[0].Start != row.start || track->events[0].Duration != row.end - row.start)) track.reset();
		}
		if (!track) {
			for (auto *s : items) Fail(*s, {.state = "render_failed", .reason = "event_mapping"});
			continue;
		}
		auto bound = Pixels(api.ass_render_frame(state.renderer.get(), track.get(), time, nullptr), o);
		for (auto *s : items) {
			s->logical.status = s->ink.status = {.state = "unsupported", .reason = "isolated_coverage_only"};
			if (s->layout) s->layout->status = s->logical.status;
			if (s->backdrop) s->backdrop->status = s->logical.status;
			s->coverage = bound;
			s->status = bound.status;
		}
	}
}

}
