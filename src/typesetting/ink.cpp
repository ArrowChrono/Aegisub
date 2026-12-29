#include "ink.h"
#include "../ass_style.h"
#include "../font_file_lister.h"
#include "../font_matching_libass.h"
#ifdef _WIN32
#include "../gdi_font_resolver.h"
#include "../font_glyph_coverage_gdi.h"
#include <libaegisub/charset_conv_win.h>
#endif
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
	measure::AssMeasurementService service;
#ifdef _WIN32
	std::unique_ptr<GdiFontResolver> gdi;
	std::string catalog_name;
#endif
	FontCollectorEventSink sink = [](FontCollectorEvent const&) {};
	std::unique_ptr<ILibassFontProvider> catalog;
	explicit State(Environment e) : env(std::move(e)), service(env.backend) {
		Check(env.play);
		Check(env.layout);
		Check(env.storage);
		Check(env.output);
		Require(!env.external_fonts && (!env.fonts || env.fonts->empty()), _("Transient and system font ownership cannot be distinguished."));
#ifdef _WIN32
		if (env.backend == measure::Backend::Kasane) {
			gdi = std::make_unique<GdiFontResolver>();
			Require(gdi->available(), _("Font catalog unavailable."));
		}
#else
#if defined(AEGISUB_FONTCOLLECTOR_ENABLE_FONTCONFIG) || !defined(__APPLE__)
		catalog = std::make_unique<FontConfigFontFileLister>(sink, true);
#endif
		Require(catalog != nullptr, _("Font catalog unavailable."));
#endif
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
#ifdef _WIN32
		if (gdi) {
			// This checks one physical GDI selection. The requested run name alone cannot identify a shaped glyph.
			Require(s.encoding >= 0 && s.encoding <= 255, _("Unsupported font, size or scale."));
			const int weight = s.bold ? FW_BOLD : FW_NORMAL;
			bool covered = false;
			auto probe = gdi->ProbeWithSelection(s.font, weight, s.italic, s.encoding, QuantizeAssHeightForGdiProbe(s.fontsize), [&](GdiFontSelectionView const& view) {
				if (view.local_file_path.empty() || view.face_index < 0 || view.physical_bold != s.bold || view.physical_italic != s.italic) return;
				if (s.encoding != DEFAULT_CHARSET && GetTextCharset(view.dc) != s.encoding) return;
				for (auto const& sample : samples) {
					std::string missing;
					if (FAILED(font_collector::gdi::AppendMissingGlyphs(view.dc, agi::charset::ConvertW(sample), missing)) || !missing.empty()) return;
				}
				covered = true;
			});
			Require(probe.success && probe.matches_requested_family && probe.outcome.status == FontVariantStatus::Canonical && probe.outcome.realized_weight == weight && probe.outcome.realized_italic == s.italic, _("Ambiguous sample font."));
			Require(covered, _("Missing sample glyphs."));
			return;
		}
		if (!catalog || (!catalog_name.empty() && catalog_name != s.font)) {
			catalog = CreateDWriteLibassFontProvider(sink, {}, s.font);
			catalog_name = s.font;
		}
#endif
		auto select = [&] {
			return SelectLibassFontFaces(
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
		};
		auto result = select();
#ifdef _WIN32
		// A failed direct match needs the full catalog for default and fallback diagnostics.
		if (!catalog_name.empty() && (!result.missing_codepoints.empty() || std::ranges::any_of(result.candidates, [](auto const& candidate) {
				return candidate.source != LibassFontMatchSource::Requested;
			}))) {
			catalog = CreateDWriteLibassFontProvider(sink);
			catalog_name.clear();
			result = select();
		}
#endif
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
		auto result = service.MeasureGlyphs(env, std::move(style), text, metrics != nullptr);
		auto span = axis == Axis::Width ? result.width : result.height;
		if (metrics) *metrics = std::move(result);
		return span;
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
	if (best.accepted && state->env.backend == measure::Backend::Kasane) state->Verify(check, b);
	best.accepted = best.accepted && std::abs(best.height - goal) <= tolerance && state->Median(check, b, axis) == best.height;
	return best;
}
}
