#include "video_overlay_draw_context_opengl.h"

#include "gl_wrap.h"

#include <stdexcept>

OpenGLVideoOverlayDrawContext::OpenGLVideoOverlayDrawContext(OpenGLWrapper& gl) : gl(gl) {}
void OpenGLVideoOverlayDrawContext::SetLineColour(agi::Color const& colour, float alpha, int width) { gl.SetLineColour(colour, alpha, width); }
void OpenGLVideoOverlayDrawContext::SetFillColour(agi::Color const& colour, float alpha) { gl.SetFillColour(colour, alpha); }
void OpenGLVideoOverlayDrawContext::SetInvert() { gl.SetInvert(); }
void OpenGLVideoOverlayDrawContext::ClearInvert() { gl.ClearInvert(); }
void OpenGLVideoOverlayDrawContext::DrawLine(Vector2D p1, Vector2D p2) { gl.DrawLine(p1, p2); }
void OpenGLVideoOverlayDrawContext::DrawLines(size_t dim, float const *lines, size_t n) { gl.DrawLines(dim, lines, n); }
void OpenGLVideoOverlayDrawContext::DrawLineStrip(Vector2D const *points, size_t n) { gl.DrawLineStrip(points, n); }
void OpenGLVideoOverlayDrawContext::DrawRectangle(Vector2D p1, Vector2D p2) { gl.DrawRectangle(p1, p2); }
void OpenGLVideoOverlayDrawContext::DrawPolygon(Vector2D const *points, size_t n) { gl.DrawPolygon(points, n); }
void OpenGLVideoOverlayDrawContext::DrawMultiPolygon(std::vector<float> const& points, std::vector<int> const& start, std::vector<int> const& count, Vector2D video_pos, Vector2D video_size, bool invert) { gl.DrawMultiPolygon(points, start, count, video_pos, video_size, invert); }
void OpenGLVideoOverlayDrawContext::DrawCircle(Vector2D center, float radius) { gl.DrawCircle(center, radius); }
void OpenGLVideoOverlayDrawContext::DrawTriangle(Vector2D p1, Vector2D p2, Vector2D p3) { gl.DrawTriangle(p1, p2, p3); }
VideoOverlayTextExtent OpenGLVideoOverlayDrawContext::MeasureText(std::string const&, VideoOverlayTextStyle const&) { throw std::logic_error("This OpenGL overlay context has no text renderer"); }
void OpenGLVideoOverlayDrawContext::DrawText(std::string const&, int, int, VideoOverlayTextStyle const&) { throw std::logic_error("This OpenGL overlay context has no text renderer"); }
