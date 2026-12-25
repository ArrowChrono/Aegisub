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

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <utility>

#include <wx/bmpbndl.h>
#include <wx/defs.h>
#include <wx/localedefs.h>

#include "bitmap.h"
#include "default_config.h"

class wxBitmap;
class wxIcon;
namespace aegisub::theme { struct IconPalette; }
enum class IconState : std::uint8_t { Normal, Disabled, Selected };
class IconProvider {
public:
	static void Bind(aegisub::theme::IconPalette const* palette);
	static wxBitmapBundle Bundle(std::span<const unsigned char> svg, int direction, IconState state = IconState::Normal);
};

wxBitmap SplashBitmap();
std::pair<const char *, size_t> libresrc_getconfig(const unsigned char *data, size_t size);
#define CMD_ICON_BUNDLE_GET(icon, dir) IconProvider::Bundle(svg_##icon, dir)
#define CMD_ICON_GET(icon, dir, size) CMD_ICON_BUNDLE_GET(icon, dir).GetBitmap(wxSize(size, size))
#define GETICON(icon) CMD_ICON_BUNDLE_GET(icon, wxLayout_Default).GetIcon(wxSize(16, 16))
