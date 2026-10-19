// Copyright (c) 2026
// All rights reserved.

#include "skia_runtime/skia_text_layout_cache.h"

#ifdef AEGISUB_WITH_SKIA_VIDEO_TOOLS
#include <include/core/SkCanvas.h>
#include <include/core/SkColor.h>
#include <include/core/SkFont.h>
#include <include/core/SkFontMgr.h>
#include <include/core/SkFontMetrics.h>
#include <include/core/SkPaint.h>
#include <include/core/SkRect.h>
#include <include/core/SkFontStyle.h>
#include <include/core/SkTypeface.h>
#ifdef _WIN32
#include <include/ports/SkTypeface_win.h>
#endif
#endif

#include <algorithm>
#include <cmath>
#include <functional>

namespace {
#ifdef AEGISUB_WITH_SKIA_VIDEO_TOOLS
SkColor ToSkColor(agi::Color const& colour) {
	return SkColorSetARGB((255 - colour.a), colour.r, colour.g, colour.b);
}

SkFontStyle ToSkFontStyle(VideoOverlayTextStyle const& style) {
	return SkFontStyle(
		style.bold ? SkFontStyle::kBold_Weight : SkFontStyle::kNormal_Weight,
		SkFontStyle::kNormal_Width,
		style.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant);
}

sk_sp<SkFontMgr> CreateFontManager() {
#ifdef _WIN32
	if (auto font_mgr = SkFontMgr_New_DirectWrite())
		return font_mgr;

	if (auto font_mgr = SkFontMgr_New_GDI())
		return font_mgr;
#endif

	return SkFontMgr::RefEmpty();
}

SkFontMgr *GetFontManager() {
	static sk_sp<SkFontMgr> const font_mgr = CreateFontManager();
	return font_mgr.get();
}
#endif
}

bool SkiaTextLayoutCache::FontKey::operator==(FontKey const& other) const noexcept {
	return face == other.face
		&& size == other.size
		&& bold == other.bold
		&& italic == other.italic;
}

size_t SkiaTextLayoutCache::FontKeyHash::operator()(FontKey const& key) const noexcept {
	size_t hash = std::hash<std::string>()(key.face);
	hash ^= std::hash<int>()(key.size) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
	hash ^= std::hash<bool>()(key.bold) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
	hash ^= std::hash<bool>()(key.italic) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
	return hash;
}

sk_sp<SkTypeface> SkiaTextLayoutCache::ResolveTypeface(VideoOverlayTextStyle const& style) {
#ifdef AEGISUB_WITH_SKIA_VIDEO_TOOLS
	FontKey const key { style.face, style.size, style.bold, style.italic };
	auto const existing = typefaces.find(key);
	if (existing != typefaces.end())
		return existing->second;

	auto *font_mgr = GetFontManager();
	auto typeface = font_mgr
		? font_mgr->matchFamilyStyle(
			style.face.empty() ? nullptr : style.face.c_str(),
			ToSkFontStyle(style))
		: nullptr;
	if (!typeface && font_mgr)
		typeface = font_mgr->matchFamilyStyle(nullptr, ToSkFontStyle(style));
	if (!typeface && font_mgr)
		typeface = font_mgr->matchFamilyStyle(nullptr, SkFontStyle::Normal());
	if (!typeface)
		return nullptr;
	typefaces.emplace(key, typeface);
	return typeface;
#else
	(void)style;
	return nullptr;
#endif
}

VideoOverlayTextExtent SkiaTextLayoutCache::MeasureText(std::string const& text, VideoOverlayTextStyle const& style) {
#ifdef AEGISUB_WITH_SKIA_VIDEO_TOOLS
	// The recorder calls MeasureText once for the label placement and once again
	// while recording DrawText. Colour / outline are deliberately excluded from
	// the key because they do not affect metrics.
	if (last_measured_key
		&& last_measured_key->text == text
		&& last_measured_key->font.face == style.face
		&& last_measured_key->font.size == style.size
		&& last_measured_key->font.bold == style.bold
		&& last_measured_key->font.italic == style.italic) {
		return last_measured_size;
	}
	auto remember_measurement = [&](VideoOverlayTextExtent measured) {
		if (!last_measured_key)
			last_measured_key.emplace();
		last_measured_key->text = text;
		last_measured_key->font.face = style.face;
		last_measured_key->font.size = style.size;
		last_measured_key->font.bold = style.bold;
		last_measured_key->font.italic = style.italic;
		last_measured_size = measured;
		return measured;
	};

	auto typeface = ResolveTypeface(style);
	if (!typeface)
		return remember_measurement(VideoOverlayTextExtent(0, 0));
	SkFont font(typeface, style.size);
	font.setEdging(SkFont::Edging::kAntiAlias);

	SkRect bounds;
	float const advance = font.measureText(
		text.data(),
		text.size(),
		SkTextEncoding::kUTF8,
		&bounds,
		nullptr);

	SkFontMetrics metrics;
	font.getMetrics(&metrics);
	VideoOverlayTextExtent const measured(
		static_cast<int>(std::ceil(std::max(advance, bounds.width()))),
		static_cast<int>(std::ceil(metrics.fDescent - metrics.fAscent)));

	return remember_measurement(measured);
#else
	(void)text;
	(void)style;
	return VideoOverlayTextExtent();
#endif
}

void SkiaTextLayoutCache::DrawText(SkCanvas &canvas, std::string const& text, int x, int y, VideoOverlayTextStyle const& style) {
#ifdef AEGISUB_WITH_SKIA_VIDEO_TOOLS
	auto typeface = ResolveTypeface(style);
	if (!typeface)
		return;
	SkFont font(typeface, style.size);
	font.setEdging(SkFont::Edging::kAntiAlias);

	SkFontMetrics metrics;
	font.getMetrics(&metrics);
	float const baseline = static_cast<float>(y) - metrics.fAscent;

	SkPaint paint;
	paint.setAntiAlias(true);
	paint.setColor(ToSkColor(style.colour));

	if (style.outline) {
		SkPaint outline = paint;
		outline.setStyle(SkPaint::kStroke_Style);
		outline.setStrokeWidth(2.0f);
		outline.setColor(SK_ColorBLACK);
		canvas.drawSimpleText(text.data(), text.size(), SkTextEncoding::kUTF8, x, baseline, font, outline);
	}

	canvas.drawSimpleText(text.data(), text.size(), SkTextEncoding::kUTF8, x, baseline, font, paint);
#else
	(void)canvas;
	(void)text;
	(void)x;
	(void)y;
	(void)style;
#endif
}
