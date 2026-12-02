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

#include <unordered_map>
#include <vector>

#include <wx/bitmap.h>
#include <wx/bmpbndl.h>
#include <wx/icon.h>
#include <wx/image.h>
#include <wx/intl.h>
#include <wx/module.h>
#include <wx/mstream.h>

namespace {
wxBitmap decode_png(std::span<const unsigned char> png, bool mirror) {
	wxMemoryInputStream stream(png.data(), png.size());
	wxImage image(stream);
	return wxBitmap(mirror ? image.Mirror() : image);
}

class EmbeddedIconBundle final : public wxBitmapBundleImpl {
	static constexpr std::array widths{16, 24, 32, 48, 64};
	struct Entry {
		wxSize size;
		std::span<const unsigned char> png; // Empty for a rescaled bitmap.
		wxBitmap bitmap;
	};
	std::vector<Entry> entries;
	bool const mirror;

	wxBitmap BitmapAt(size_t index) {
		auto& entry = entries[index];
		if (!entry.bitmap.IsOk()) {
			entry.bitmap = decode_png(entry.png, mirror);
		}
		return entry.bitmap;
	}

	double GetNextAvailableScale(size_t& index) const override {
		while (index < entries.size()) {
			auto const& entry = entries[index++];
			if (!entry.png.empty()) {
				return static_cast<double>(entry.size.y) / widths.front();
			}
		}
		return 0.0;
	}

	static auto SizeKey(wxSize size) {
#if wxCHECK_VERSION(3, 2, 5)
		return std::pair{size.y, size.x};
#else
		// Older wx bitmap sets consider any bitmap of the same height a match.
		return size.y;
#endif
	}

public:
	EmbeddedIconBundle(EmbeddedIcon::Pngs const& pngs, bool mirror) : mirror(mirror) {
		entries.reserve(widths.size());
		for (size_t i = 0; i < widths.size(); ++i) {
			entries.push_back({.size = {widths[i], widths[i]}, .png = pngs[i], .bitmap = {}});
		}
	}

	[[nodiscard]] wxSize GetDefaultSize() const override { return {widths.front(), widths.front()}; }
	[[nodiscard]] wxSize GetPreferredBitmapSizeAtScale(double scale) const override { return DoGetPreferredSize(scale); }

	wxBitmap GetBitmap(wxSize const& size) override {
		// Before wx 3.2.6, even the smallest generated size went after the first
		// original. GetIndexToUpscale() uses positions in this same sequence.
		size_t insert_at = wxCHECK_VERSION(3, 2, 6) ? 0 : 1;
		size_t source = 0;
		auto const requested = SizeKey(size);
		for (; source < entries.size(); ++source) {
			auto const& entry = entries[source];
			auto const key = SizeKey(entry.size);
			if (key == requested) {
				return BitmapAt(source);
			}
			if (key < requested) {
				insert_at = source + 1;
			}
			else if (!entry.png.empty()) {
				break;
			}
		}
		if (source == entries.size()) {
			insert_at = entries.size();
			source = GetIndexToUpscale(size);
		}

		auto bitmap = BitmapAt(source);
		wxBitmap::Rescale(bitmap, size);
		entries.insert(entries.begin() + insert_at, {.size = size, .png = {}, .bitmap = bitmap});
		return bitmap;
	}
};

class EmbeddedIconModule final : public wxModule {
	wxDECLARE_DYNAMIC_CLASS(EmbeddedIconModule);
	bool OnInit() override { return true; }
	void OnExit() override { bundles.clear(); }

public:
	// Only the GUI thread requests bundles or releases their native bitmaps.
	static inline std::unordered_map<EmbeddedIcon::Pngs const*, std::array<wxBitmapBundle, 2>> bundles;
};
wxIMPLEMENT_DYNAMIC_CLASS(EmbeddedIconModule, wxModule);
}

wxBitmap libresrc_getimage(const unsigned char *buff, size_t size) {
	return decode_png({buff, size}, false);
}

wxBitmap libresrc_getimage_resized(const unsigned char* buff, size_t size, int dir, int resize) {
	wxMemoryInputStream mem(buff, size);
	if (dir != wxLayout_RightToLeft)
		return wxBitmap(wxImage(mem).Scale(resize, resize, wxIMAGE_QUALITY_HIGH));
	return wxBitmap(wxImage(mem).Scale(resize, resize, wxIMAGE_QUALITY_HIGH).Mirror());
}

wxBitmapBundle EmbeddedIcon::GetBundle(Pngs const& pngs, int direction) {
	bool const mirror = direction == wxLayout_RightToLeft;
	auto& bundle = EmbeddedIconModule::bundles[&pngs][static_cast<size_t>(mirror)];
	if (!bundle.IsOk()) {
		bundle = wxBitmapBundle::FromImpl(new EmbeddedIconBundle(pngs, mirror));
	}
	return bundle;
}

wxIcon libresrc_geticon(const unsigned char *buff, size_t size) {
	wxMemoryInputStream mem(buff, size);
	wxIcon icon;
	icon.CopyFromBitmap(wxBitmap(wxImage(mem)));
	return icon;
}

std::pair<const char *, size_t> libresrc_getconfig(const unsigned char *data, size_t size) {
	return {reinterpret_cast<const char *>(data), size};
}
