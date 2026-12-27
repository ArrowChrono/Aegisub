#include "ink.h"
#include "../ass_style.h"
#include "../font_file_lister.h"
#include "../font_matching_libass.h"
#include "../libass_runtime.h"
#include "../transient_font_set.h"
#include "../translation_service.h"
#include <libaegisub/icu.h>
#ifndef AEGISUB_SYSTEM_ICU
#include <unicode/utf8.h>
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <stdexcept>
#include <tuple>

namespace aegisub::ink {
namespace {
void Require(bool ok, std::string const& message) {
	if (!ok) throw std::invalid_argument(message);
}
void Check(Canvas c) {
	Require(c.width > 0 && c.height > 0 && c.width <= 16384 && c.height <= 16384 && c.width * c.height <= 36000000,
			_("Invalid measurement canvas."));
}
}
struct Renderer::State {
	libass::runtime::Api const& api = libass::runtime::GetApi();
	std::unique_ptr<ASS_Library, decltype(api.ass_library_done)> library{api.ass_library_init(), api.ass_library_done};
	std::unique_ptr<ASS_Renderer, decltype(api.ass_renderer_done)> renderer{nullptr, api.ass_renderer_done};
};
Renderer::Renderer(Canvas storage, Canvas output, std::shared_ptr<TransientFontSet const> const& fonts)
	: state(std::make_unique<State>()) {
	Check(storage);
	Check(output);
	auto const& api = state->api;
	auto lib = state->library.get();
	Require(lib, _("Cannot initialize the measurement library."));
	api.ass_set_extract_fonts(lib, 0);
	if (fonts)
		for (auto const& f : fonts->fonts) {
			Require(!f.bytes.empty() && f.bytes.size() <= INT_MAX, _("Invalid transient font."));
			api.ass_add_font(lib, f.original_name.c_str(), f.bytes.data(), static_cast<int>(f.bytes.size()));
		}
	state->renderer.reset(api.ass_renderer_init(lib));
	auto r = state->renderer.get();
	Require(r, _("Cannot initialize the measurement renderer."));
	api.ass_set_frame_size(r, output.width, output.height);
	api.ass_set_storage_size(r, storage.width, storage.height);
	api.ass_set_font_scale(r, 1.0);
	api.ass_set_fonts(r, nullptr, "Arial", 1, nullptr, 1);
}
Renderer::~Renderer() = default;
std::vector<Image> Renderer::Render(std::string script) {
	auto const& api = state->api;
	std::unique_ptr<ASS_Track, decltype(api.ass_free_track)> track(
		api.ass_read_memory(state->library.get(), script.data(), script.size(), nullptr), api.ass_free_track);
	Require(track != nullptr, _("Failed to read measurement script."));
	std::vector<Image> images;
	for (auto p = api.ass_render_frame(state->renderer.get(), track.get(), 500, nullptr); p; p = p->next) {
		if (p->w <= 0 || p->h <= 0) continue;
		Image image{.x = p->dst_x,
					.y = p->dst_y,
					.width = p->w,
					.height = p->h,
					.type = p->type,
					.color = p->color,
					.pixels = {}};
		image.pixels.reserve(static_cast<size_t>(p->w) * p->h);
		for (int y = 0; y < p->h; ++y) {
			auto row = p->bitmap + static_cast<size_t>(y) * p->stride;
			image.pixels.insert(image.pixels.end(), row, row + p->w);
		}
		images.push_back(std::move(image));
	}
	return images;
}
namespace {
std::vector<std::string> Samples(std::string const& text) {
	std::vector<std::string> samples;
	for (size_t start = 0; start < text.size();) {
		auto end = text.find('|', start);
		samples.push_back(text.substr(start, end - start));
		if (end == text.npos) break;
		start = end + 1;
	}
	Require(samples.size() >= 3 && samples.size() <= 12, _("Use 3 to 12 representative samples separated by |."));
	return samples;
}
void Plain(std::string const& text) {
	Require(!text.empty() && text.size() <= 512 && text.find_first_of("{}\\\r\n") == text.npos &&
				text.find('\0') == text.npos,
			_("Measurement requires plain single-line text."));
}
}
struct Meter::State {
	Environment env;
	Renderer renderer;
	FontCollectorEventSink sink = [](FontCollectorEvent const&) {};
	std::unique_ptr<ILibassFontProvider> catalog;
	explicit State(Environment e) : env(std::move(e)), renderer(env.storage, env.output, env.fonts) {
		Check(env.play);
		Check(env.layout);
		Require(!env.fonts || env.fonts->empty(), _("Transient and system font ownership cannot be distinguished."));
#ifdef _WIN32
		catalog = CreateDWriteLibassFontProvider(sink);
#elif defined(AEGISUB_FONTCOLLECTOR_ENABLE_FONTCONFIG) || !defined(__APPLE__)
		catalog = std::make_unique<FontConfigFontFileLister>(sink, true);
#endif
		Require(catalog != nullptr, _("Font catalog unavailable."));
	}
	void Verify(AssStyle const& s, std::vector<std::string> const& samples) {
		Require(!s.font.empty() && s.font.front() != '@' && s.font.find_first_of(",\r\n") == s.font.npos &&
					s.scalex > 0 && s.scaley > 0 && s.fontsize >= 1 && s.fontsize <= 1000,
				_("Unsupported font, size or scale."));
		std::vector<uint32_t> codes;
		for (auto const& sample : samples) {
			Plain(sample);
			int n = static_cast<int>(sample.size());
			for (int i = 0; i < n;) {
				int32_t cp;
				U8_NEXT(reinterpret_cast<uint8_t const *>(sample.data()), i, n, cp);
				Require(cp >= 32, _("Invalid sample text."));
				codes.push_back(cp);
			}
		}
		auto result = SelectLibassFontFaces(
			catalog->GetLibassFaces(),
			{.family = s.font, .weight = s.bold ? 700 : 400, .italic = s.italic, .default_family = "Arial"}, codes,
			[&](size_t f, uint32_t c) {
				return catalog->HasLibassGlyph(f, c);
			},
			{},
			[&](auto name, auto c) {
				return catalog->GetLibassFallback(name, c);
			},
			true);
		Require(result.missing_codepoints.empty(), _("Missing sample glyphs."));
		for (auto const& candidate : result.candidates)
			if (!candidate.selected_codepoints.empty()) {
				Require(candidate.source != LibassFontMatchSource::Default,
						_("Only the default font covers the sample."));
				Require(candidate.source == LibassFontMatchSource::Requested,
						_("The sample requires a fallback font."));
			}
		Require(!result.ambiguous && result.faces.size() == 1 && !result.candidates.empty(),
				_("Ambiguous sample font."));
	}
	int Height(AssStyle style, std::string const& text, InkMetrics *metrics = nullptr, Axis axis = Axis::Height) {
		auto [w, h] = env.output;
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
		auto images = renderer.Render(std::move(script));
		int top = h, bottom = -1, left = w, right = -1;
		for (auto const& image : images) {
			if (image.type != ASS_Image::IMAGE_TYPE_CHARACTER) continue;
			for (int y = 0; y < image.height; ++y)
				for (int x = 0; x < image.width; ++x) {
					if (image.pixels[static_cast<size_t>(y) * image.width + x] < 32) continue;
					int px = image.x + x, py = image.y + y;
					if (px < 3 || py < 3 || px >= w - 3 || py >= h - 3) return -1;
					left = std::min(left, px);
					right = std::max(right, px);
					top = std::min(top, py);
					bottom = std::max(bottom, py);
				}
		}
		if (bottom < top) return 0;
		int height = bottom - top + 1;
		if (!metrics) return axis == Axis::Width ? right - left + 1 : height;

		// Size search only needs the span. Composite the cropped mask once
		// for explicit observations so overlapping fragments count only once.
		int width = right - left + 1;
		std::vector<unsigned char> coverage(width * height);
		for (auto const& image : images) {
			if (image.type != ASS_Image::IMAGE_TYPE_CHARACTER) continue;
			for (int y = std::max(top, image.y); y <= std::min(bottom, image.y + image.height - 1); ++y)
				for (int x = std::max(left, image.x); x <= std::min(right, image.x + image.width - 1); ++x) {
					auto a = image.pixels[static_cast<size_t>(y - image.y) * image.width + x - image.x];
					auto& pixel = coverage[(y - top) * width + x - left];
					pixel = static_cast<unsigned char>(a + pixel * (255 - a) / 255);
				}
		}
		auto sum = std::accumulate(coverage.begin(), coverage.end(), uint64_t{});
		*metrics = {.width = width, .height = height, .area = sum / 255., .density = sum / (255. * width * height), .coverage = std::move(coverage),
					.left = left, .top = top};
		return height;
	}
	int Median(AssStyle const& style, std::vector<std::string> const& samples, Axis axis) {
		std::vector<int> heights;
		for (auto const& text : samples) {
			auto h = Height(style, text, nullptr, axis);
			if (h <= 0) return h;
			heights.push_back(h);
		}
		std::ranges::sort(heights);
		return heights[heights.size() / 2];
	}
};
Meter::Meter(Environment env) : state(std::make_unique<State>(std::move(env))) {}
Meter::~Meter() = default;
void Meter::VerifyFont(AssStyle const& style, std::string const& text) const {
	state->Verify(style, {text});
}
int Meter::Observe(AssStyle const& style, std::string const& text) {
	Plain(text);
	auto h = state->Height(style, text);
	Require(h > 0, _("Text is clipped or empty."));
	return h;
}
std::optional<int> Meter::TryMedianInk(AssStyle const& style, std::string const& text, Axis axis) {
	auto samples = Samples(text);
	state->Verify(style, samples);
	auto span = state->Median(style, samples, axis);
	if (span <= 0) return std::nullopt;
	return span;
}
int Meter::MedianInk(AssStyle const& style, std::string const& text, Axis axis) {
	auto span = TryMedianInk(style, text, axis);
	Require(span.has_value(), _("Sample is clipped or empty."));
	return *span;
}
InkMetrics Meter::MeasureInk(AssStyle const& style, std::string const& text) {
	VerifyFont(style, text);
	InkMetrics metrics{};
	Require(state->Height(style, text, &metrics) > 0, _("Text is clipped or empty."));
	return metrics;
}
Fit Meter::Solve(AssStyle const& reference, AssStyle const& target, std::string const& from, std::string const& to,
				 double ratio, Axis axis) {
	Require(ratio > 0 && ratio <= 10, _("Invalid fields, ratio or selection."));
	auto a = Samples(from), b = Samples(to);
	state->Verify(reference, a);
	state->Verify(target, b);
	double ref = state->Median(reference, a, axis), current = state->Median(target, b, axis);
	Require(ref > 0 && current > 0, _("Sample is clipped or empty."));
	double goal = ref * ratio, tolerance = std::max(1., goal * .02);
	Fit best{.size = target.fontsize, .reference = ref, .current = current, .height = current, .accepted = true};
	if (target.fontsize == std::round(target.fontsize) && current == goal) return best;
	best.accepted = false;
	auto rank = [&](double size, double height) {
		return std::tuple{std::abs(height - goal), std::abs(size - target.fontsize), size};
	};
	std::map<int, int> seen;
	auto test = [&](int tick) {
		tick = std::clamp(tick, 1, 1000);
		auto [it, fresh] = seen.try_emplace(tick);
		if (fresh) {
			auto style = target;
			style.fontsize = tick;
			auto h = it->second = state->Median(style, b, axis);
			if (h > 0 && (!best.accepted || rank(style.fontsize, h) < rank(best.size, best.height))) {
				best.accepted = true;
				best.size = style.fontsize;
				best.height = h;
			}
		}
		return it->second;
	};
	int lo = 1, hi = 1000;
	while (lo < hi) {
		int mid = (lo + hi) / 2;
		auto h = test(mid);
		if (h >= 0 && h < goal)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (int center : {lo, static_cast<int>(std::round(target.fontsize)),
					   static_cast<int>(std::clamp(target.fontsize * goal / current, 1., 1000.))})
		for (int i = -3; i <= 3; ++i) test(center + i);
	auto check = target;
	check.fontsize = best.size;
	best.accepted = best.accepted && std::abs(best.height - goal) <= tolerance && state->Median(check, b, axis) == best.height;
	return best;
}
}
