#include "subtitle_grid_renderer_slot.h"

#include "grid_column_painter.h"
#include "options.h"
#include "perf_trace.h"
#include "perf_trace_log.h"
#include "grid_raster_renderer.h"
#include "skia_runtime/skia_runtime_feature.h"

#include <libaegisub/log.h>

#include <cstdlib>
#include <exception>
#include <string>

namespace aegisub::grid {
namespace {

SubtitleGridRendererBackend RuntimeRequested() noexcept {
	auto const *name = std::getenv("AEGISUB_SUBTITLE_GRID_BACKEND");
	return ResolveSubtitleGridRenderer(name ? name : "", aegisub::skia::ResolveRuntimeFeatureEnabled(
		std::getenv("AEGISUB_ENABLE_SKIA_SUBTITLE_GRID"), OPT_GET("Subtitle/Grid/Skia/Enabled")->GetBool()));
}

} // namespace

SubtitleGridRendererSlot::SubtitleGridRendererSlot()
: state_(RuntimeRequested()) {
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
	if (state_.Requested() == SubtitleGridRendererBackend::Skia)
		renderer_ = std::make_unique<GridRasterRenderer>(state_.Requested());
#endif
#ifdef _WIN32
	if (state_.Requested() == SubtitleGridRendererBackend::Native)
		renderer_ = std::make_unique<GridRasterRenderer>(state_.Requested());
#endif
	if (!renderer_ && state_.Requested() != SubtitleGridRendererBackend::Wx)
		FallbackToWx("requested grid renderer is not built");
	LOG_I("subtitle/grid/renderer") << "requested=" << SubtitleGridRendererBackendName(state_.Requested())
		<< " active=" << BackendName();
}

SubtitleGridRendererSlot::~SubtitleGridRendererSlot() = default;

bool SubtitleGridRendererSlot::UsesRaster() const noexcept {
	return renderer_ != nullptr;
}

bool SubtitleGridRendererSlot::NeedsFullPaint(wxSize const& size) const noexcept {
	return renderer_ && renderer_->NeedsFullPaint(size);
}

bool SubtitleGridRendererSlot::SupportsContentScale(double content_scale) const noexcept {
#ifdef _WIN32
	constexpr bool LogicalCoordinatesAreDevicePixels = true;
#else
	constexpr bool LogicalCoordinatesAreDevicePixels = false;
#endif
	return SupportsGridRasterContentScale(
		content_scale, LogicalCoordinatesAreDevicePixels);
}

SubtitleGridRendererSlot::PaintResult SubtitleGridRendererSlot::Paint(
	wxDC& target,
	wxSize const& size,
	wxRegion const& update_region,
	wxFont const& font,
	std::function<void(GridColumnPainter&)> const& paint,
	double plan_ms) {
	if (!UsesRaster())
		return PaintResult::Failed;

	std::string error;
	bool presented = false;
	try {
		presented = renderer_->Paint(
			target,
			size,
			update_region,
			font,
			paint,
			plan_ms,
			error);
	}
	catch (std::exception const& exception) {
		error = exception.what();
	}
	catch (...) {
		error = "unknown subtitle grid raster failure";
	}
	if (presented) {
		state_.MarkPresented();
		if (perf_trace::IsCategoryEnabled(perf_trace::Category::Log)) {
			auto const trace = renderer_->Stats().last_frame;
			auto const& before = trace.text_before;
			perf_trace::FrameLog(state_.Active() == SubtitleGridRendererBackend::Native
				? "subtitle/grid/native_frame" : "subtitle/grid/skia_frame").stream()
				<< "plan_ms=" << trace.plan_ms
				<< " before_hits=" << before.layout_hits
				<< " before_misses=" << before.layout_misses
				<< " before_evictions=" << before.layout_evictions
				<< " paint_ms=" << trace.paint_ms
				<< " text_layout_ms=" << trace.text_layout_ms
				<< " text_raster_ms=" << trace.text_raster_ms
				<< " geometry_raster_ms=" << trace.geometry_raster_ms
				<< " copy_ms=" << trace.copy_ms
				<< " present_ms=" << trace.present_ms
				<< " total_ms=" << trace.total_ms
				<< " dirty_rectangles=" << trace.dirty_rectangles
				<< " dirty_pixels=" << trace.dirty_pixels
				<< " copied_bytes=" << trace.copied_bytes
				<< " layout_hits=" << trace.text_cache.layout_hits
				<< " layout_misses=" << trace.text_cache.layout_misses
				<< " layout_evictions=" << trace.text_cache.layout_evictions
				<< " layout_entries=" << trace.text_cache.layout_entries
				<< " layout_bytes=" << trace.text_cache.layout_bytes;
		}
		return PaintResult::Presented;
	}

	if (error.empty())
		error = "subtitle grid raster frame was not presented";
	FallbackToWx(error);
	return PaintResult::Failed;
}

void SubtitleGridRendererSlot::FallbackToWx(std::string_view error) {
	if (state_.MarkFailed(error) != SubtitleGridRendererFailureAction::QueueWxFullRefresh)
		return;
	++generation_;
	renderer_.reset();
	LOG_W("subtitle/grid/renderer") << SubtitleGridRendererBackendName(state_.Requested())
		<< " renderer failed; switching this grid to wx: " << error;
}

std::unique_ptr<GridColumnPainter> SubtitleGridRendererSlot::CreateMeasurementPainter(
	wxFont const& font) {
	if (!UsesRaster())
		return {};
	std::string error;
	try {
		if (auto painter = renderer_->CreateMeasurementPainter(font, error))
			return painter;
	}
	catch (std::exception const& exception) {
		error = exception.what();
	}
	FallbackToWx(error.empty() ? "Grid text measurement backend is unavailable" : error);
	return {};
}

void SubtitleGridRendererSlot::InvalidateSystemFonts() noexcept {
	if (renderer_)
		renderer_->InvalidateSystemFonts();
}

} // namespace aegisub::grid
