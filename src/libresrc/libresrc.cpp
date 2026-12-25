// Copyright (c) 2009, Amar Takhar <verm@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#include "libresrc.h"
#include "../theme/theme_palette.h"
#include <stdexcept>

#include <unordered_map>

#include <wx/bitmap.h>
#include <wx/bmpbndl.h>
#include <wx/icon.h>
#include <wx/image.h>
#include <wx/module.h>
#include <wx/mstream.h>

namespace {
using aegisub::theme::IconPalette;
IconPalette const* active_palette = nullptr;
// Preserve the old toolbar density at fractional DPI. wx still rasterizes and caches the SVG.
class SizedSvgBundle final : public wxBitmapBundleImpl {
	wxBitmapBundle svg;
	bool convert_disabled;

	double GetNextAvailableScale(size_t& index) const override {
		static constexpr std::array scales{1.0, 1.5, 2.0, 3.0, 4.0};
		return index < scales.size() ? scales[index++] : 0.0;
	}

public:
	SizedSvgBundle(wxBitmapBundle const& source, bool disabled) : svg(source), convert_disabled(disabled) {
#if wxCHECK_VERSION(3, 4, 0)
		if (disabled) svg = source.MakeDisabled();
		convert_disabled = false;
#endif
	}
	[[nodiscard]] wxSize GetDefaultSize() const override { return svg.GetDefaultSize(); }
	[[nodiscard]] wxSize GetPreferredBitmapSizeAtScale(double scale) const override { return DoGetPreferredSize(scale); }
	wxBitmap GetBitmap(wxSize const& size) override {
		auto bitmap = svg.GetBitmap(size);
		return convert_disabled ? bitmap.ConvertToDisabled() : bitmap;
	}
};

struct SvgIcon {
	IconPalette palette;
	std::array<wxBitmapBundle, 6> variants;
};
std::unordered_map<unsigned char const*, SvgIcon> svg_icons;

class EmbeddedIconModule final : public wxModule {
	wxDECLARE_DYNAMIC_CLASS(EmbeddedIconModule);
	bool OnInit() override { return true; }
	void OnExit() override { IconProvider::Bind(nullptr); }
};
wxIMPLEMENT_DYNAMIC_CLASS(EmbeddedIconModule, wxModule);
}

wxBitmap SplashBitmap() {
	wxMemoryInputStream stream(splash, sizeof(splash));
	return wxBitmap(wxImage(stream, wxBITMAP_TYPE_PNG));
}

std::pair<const char *, size_t> libresrc_getconfig(const unsigned char *data, size_t size) {
	return {reinterpret_cast<const char *>(data), size};
}

void IconProvider::Bind(IconPalette const* palette) {
	svg_icons.clear();
	active_palette = palette;
}

wxBitmapBundle IconProvider::Bundle(std::span<const unsigned char> svg, int direction, IconState state) {
	// Embedded resources have stable addresses. wx caches each bundle's latest raster size.
	static const IconPalette fallback{.foreground = {}, .disabled = {128, 128, 128}, .selected = {255, 255, 255}, .accent = {23, 84, 135}};
	auto const& palette = active_palette ? *active_palette : fallback;
	auto& icon = svg_icons[svg.data()];
	if (icon.palette != palette) icon = {.palette = palette, .variants = {}};
	bool const mirror = direction == wxLayout_RightToLeft;
	auto& bundle = icon.variants[2 * static_cast<size_t>(state) + mirror];
	if (bundle.IsOk()) return bundle;
	std::string data(reinterpret_cast<char const*>(svg.data()), svg.size());
	auto replace = [&](std::string_view token, agi::Color color) {
		auto text = color.GetHexFormatted();
		for (auto pos = data.find(token); pos != std::string::npos; pos = data.find(token, pos + text.size()))
			data.replace(pos, token.size(), text);
	};
	bool const symbolic = data.find("currentColor") != std::string::npos || data.find("#175487") != std::string::npos;
	auto ink = state == IconState::Disabled ? palette.disabled : state == IconState::Selected ? palette.selected : palette.foreground;
	replace("#175487", state == IconState::Normal ? palette.accent : ink);
	replace("currentColor", ink);
	if (mirror) {
		auto start = data.find('>', data.find("<svg"));
		data.insert(data.rfind("</svg>"), "</g>");
		data.insert(start + 1, "<g transform=\"translate(64 0) scale(-1 1)\">");
	}
	bundle = wxBitmapBundle::FromSVG(reinterpret_cast<wxByte const*>(data.data()), data.size(), {16, 16});
	if (!bundle.IsOk()) throw std::runtime_error("Invalid embedded SVG icon");
	bundle = wxBitmapBundle::FromImpl(new SizedSvgBundle(bundle, state == IconState::Disabled && !symbolic));
	return bundle;
}
