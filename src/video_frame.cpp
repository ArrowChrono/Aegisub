// Copyright (c) 2013, Thomas Goyne <plorkyeran@aegisub.org>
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
//
// Aegisub Project http://www.aegisub.org/

#include "video_frame_wx.h"

#include "simd/bgra_transform.h"

#include <limits>
#include <wx/image.h>

wxImage GetImage(VideoFrame const& frame) {
	// wxImage takes signed dimensions. Only the last row may omit its padding.
	if (frame.width == 0 || frame.height == 0 || frame.width > std::numeric_limits<int>::max() ||
		frame.height > std::numeric_limits<int>::max() || frame.width > frame.pitch / 4) {
		return {};
	}
	auto const row_bytes = frame.width * 4;
	if (frame.data.size() < row_bytes || frame.height - 1 > (frame.data.size() - row_bytes) / frame.pitch) {
		return {};
	}

	wxImage img(static_cast<int>(frame.width), static_cast<int>(frame.height), false);
	if (img.IsOk()) {
		aegisub::bgra::ToRgb24(frame, img.GetData());
	}
	return img;
}
