// Copyright (c) 2006, Niels Martin Hansen
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#include "automation_text_extents.h"

#include "ass_style.h"

#include <libaegisub/charset_conv_win.h>
#include <libaegisub/scoped_ptr.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <list>

namespace Automation4 {

struct AutomationTextExtentsContext::State {
	// Keep the font selected in its own memory DC. Switching fonts on a shared
	// DC forces GDI to realize the same font again for alternating styles.
	struct Font {
		LOGFONTW description;
		agi::scoped_holder<HFONT, decltype(&DeleteObject)> handle;
		agi::scoped_holder<HDC, decltype(&DeleteDC)> dc{CreateCompatibleDC(nullptr), DeleteDC};
		HGDIOBJ previous = nullptr;
		TEXTMETRICW metrics{};

		explicit Font(LOGFONTW const& lf) : description(lf), handle(CreateFontIndirectW(&lf), DeleteObject) {}

		bool Select() {
			if (handle == nullptr || dc == nullptr || SetMapMode(dc, MM_TEXT) == 0) {
				return false;
			}
			previous = SelectObject(dc, handle);
			return previous != nullptr && previous != HGDI_ERROR && GetTextMetricsW(dc, &metrics) != FALSE;
		}

		~Font() {
			if (previous != nullptr && previous != HGDI_ERROR) {
				SelectObject(dc, previous);
			}
		}
	};

	std::list<Font> fonts;

	Font const *GetFont(LOGFONTW const& lf) {
		// Both descriptors are zero-initialized and contain the exact GDI request.
		auto it = std::ranges::find_if(fonts, [&](Font const& font) {
			return std::memcmp(&font.description, &lf, sizeof(lf)) == 0;
		});
		if (it != fonts.end()) {
			fonts.splice(fonts.begin(), fonts, it);
		}
		else {
			fonts.emplace_front(lf);
			if (!fonts.front().Select()) {
				fonts.pop_front();
				return nullptr;
			}
			if (fonts.size() > 8) {
				fonts.pop_back();
			}
		}
		return &fonts.front();
	}
};

AutomationTextExtentsContext::AutomationTextExtentsContext() = default;
AutomationTextExtentsContext::~AutomationTextExtentsContext() = default;

bool CalculateAutomationTextExtents(AssStyle const& style, std::string const& text,
									double& width, double& height, double& descent, double& extlead) {
	return AutomationTextExtentsContext{}.Calculate(style, text, width, height, descent, extlead);
}

bool AutomationTextExtentsContext::Calculate(AssStyle const& style, std::string const& text,
											double& width, double& height, double& descent, double& extlead) {
	width = height = descent = extlead = 0;
	if (!state) {
		state = std::make_unique<State>();
	}
	LOGFONTW lf = {};
	lf.lfHeight = static_cast<LONG>(style.fontsize * 64);
	lf.lfWeight = style.bold ? FW_BOLD : FW_NORMAL;
	lf.lfItalic = style.italic;
	lf.lfUnderline = style.underline;
	lf.lfStrikeOut = style.strikeout;
	lf.lfCharSet = static_cast<BYTE>(style.encoding);
	lf.lfOutPrecision = OUT_TT_PRECIS;
	lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
	lf.lfQuality = ANTIALIASED_QUALITY;
	lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
	auto const face = agi::charset::ConvertW(style.font);
	std::copy_n(face.data(), std::min<size_t>(face.size(), LF_FACESIZE - 1), lf.lfFaceName);

	auto const *font = state->GetFont(lf);
	if (font == nullptr) {
		return false;
	}
	HDC dc = font->dc;
	double const spacing = style.spacing * 64;

	std::wstring wtext(agi::charset::ConvertW(text));
	if (spacing != 0) {
		width = 0;
		for (auto c : wtext) {
			SIZE sz;
			if (GetTextExtentPoint32W(dc, &c, 1, &sz) == FALSE) {
				return false;
			}
			width += sz.cx + spacing;
			height = sz.cy;
		}
	}
	else {
		SIZE sz;
		if (GetTextExtentPoint32W(dc, wtext.data(), static_cast<int>(wtext.size()), &sz) == FALSE) {
			return false;
		}
		width = sz.cx;
		height = sz.cy;
	}

	descent = font->metrics.tmDescent;
	extlead = font->metrics.tmExternalLeading;

	width = style.scalex / 100 * width / 64;
	height = style.scaley / 100 * height / 64;
	descent = style.scaley / 100 * descent / 64;
	extlead = style.scaley / 100 * extlead / 64;

	return true;
}

}
