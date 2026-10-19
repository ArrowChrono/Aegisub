// Copyright (c) 2026
// All rights reserved.

#pragma once

#include "video_overlay_draw_context.h"

#ifdef AEGISUB_WITH_SKIA_VIDEO_TOOLS
#include <include/core/SkPaint.h>
#endif

class SkCanvas;
class SkPaint;
class SkiaTextLayoutCache;

class SkiaVideoOverlayDrawContext final : public VideoOverlayDrawContext {
	SkCanvas &canvas;
	SkCanvas *invert_canvas = nullptr;
	SkiaTextLayoutCache &text_cache;
	float device_scale = 1.0f;

	agi::Color line_colour = agi::Color{255, 255, 255};
	float line_alpha = 1.0f;
	int line_width = 1;
	agi::Color fill_colour = agi::Color{255, 255, 255};
	float fill_alpha = 1.0f;
	bool invert = false;

#ifdef AEGISUB_WITH_SKIA_VIDEO_TOOLS
	// Reused across draw calls within a single Replay() to avoid per-call SkPaint
	// construction / destruction. Fields are reset on every Make*Paint() call so
	// semantics are unchanged.
	SkPaint stroke_paint;
	SkPaint fill_paint;

	SkCanvas &GetTargetCanvas() const;
	SkPaint &MakeStrokePaint();
	SkPaint &MakeFillPaint();
#endif

public:
	SkiaVideoOverlayDrawContext(SkCanvas &canvas, SkCanvas *invert_canvas, SkiaTextLayoutCache &text_cache, float device_scale);

	void SetLineColour(agi::Color const& colour, float alpha = 1.0f, int width = 1) override;
	void SetFillColour(agi::Color const& colour, float alpha = 1.0f) override;
	void SetInvert() override;
	void ClearInvert() override;

	void DrawLine(Vector2D p1, Vector2D p2) override;
	void DrawLines(size_t dim, float const *lines, size_t n) override;
	void DrawLineStrip(Vector2D const *points, size_t n) override;
	void DrawRectangle(Vector2D p1, Vector2D p2) override;
	void DrawPolygon(Vector2D const *points, size_t n) override;
	void DrawMultiPolygon(std::vector<float> const& points, std::vector<int> const& start, std::vector<int> const& count, Vector2D video_pos, Vector2D video_size, bool invert) override;
	void DrawCircle(Vector2D center, float radius) override;
	void DrawTriangle(Vector2D p1, Vector2D p2, Vector2D p3) override;

	VideoOverlayTextExtent MeasureText(std::string const& text, VideoOverlayTextStyle const& style) override;
	void DrawText(std::string const& text, int x, int y, VideoOverlayTextStyle const& style) override;
};
