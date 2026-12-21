#include "subtitle_grid_renderer_contract.h"

#include <cmath>

namespace aegisub::grid {

bool SupportsGridRasterContentScale(
	double content_scale,
	bool logical_coordinates_are_device_pixels) noexcept {
	if (!std::isfinite(content_scale) || content_scale <= 0.0)
		return false;
	return logical_coordinates_are_device_pixels
		|| std::abs(content_scale - 1.0) <= 0.001;
}

SubtitleGridRendererBackend ResolveSubtitleGridRenderer(std::string_view override_name, bool native_enabled) noexcept {
	// Older profiles and launchers used the Skia renderer for the opt-in path.
	if (override_name == "native" || override_name == "skia" || (override_name.empty() && native_enabled))
		return SubtitleGridRendererBackend::Native;
	return SubtitleGridRendererBackend::Wx;
}

SubtitleGridRendererState::SubtitleGridRendererState(SubtitleGridRendererBackend requested) noexcept
: requested_(requested), active_(requested) { }

void SubtitleGridRendererState::MarkPresented() noexcept {
	if (active_ != SubtitleGridRendererBackend::Wx && !failed_)
		presented_ = true;
}

SubtitleGridRendererFailureAction SubtitleGridRendererState::MarkFailed(std::string_view) noexcept {
	if (active_ == SubtitleGridRendererBackend::Wx || failed_)
		return SubtitleGridRendererFailureAction::None;
	failed_ = true;
	active_ = SubtitleGridRendererBackend::Wx;
	return SubtitleGridRendererFailureAction::QueueWxFullRefresh;
}

char const *SubtitleGridRendererBackendName(SubtitleGridRendererBackend backend) noexcept {
	return backend == SubtitleGridRendererBackend::Native ? "native" : "wx";
}

} // namespace aegisub::grid
