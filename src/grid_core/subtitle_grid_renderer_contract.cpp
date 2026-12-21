#include "subtitle_grid_renderer_contract.h"

#include <libaegisub/unicode.h>

#include <cmath>
#include <cstdint>
#include <limits>

namespace aegisub::grid {

SubtitleGridParagraphDirection ResolveSubtitleGridParagraphDirection(
	std::string_view utf8) {
	if (utf8.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
		return SubtitleGridParagraphDirection::LeftToRight;
	return agi::unicode::is_rtl(utf8)
		? SubtitleGridParagraphDirection::RightToLeft
		: SubtitleGridParagraphDirection::LeftToRight;
}

bool SupportsGridRasterContentScale(
	double content_scale,
	bool logical_coordinates_are_device_pixels) noexcept {
	if (!std::isfinite(content_scale) || content_scale <= 0.0)
		return false;
	return logical_coordinates_are_device_pixels
		|| std::abs(content_scale - 1.0) <= 0.001;
}

SubtitleGridRendererBackend ResolveSubtitleGridRenderer(std::string_view override_name, bool legacy_skia) noexcept {
	if (override_name == "native") return SubtitleGridRendererBackend::Native;
	if (override_name == "skia" || (override_name.empty() && legacy_skia)) return SubtitleGridRendererBackend::Skia;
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
	if (backend == SubtitleGridRendererBackend::Native) return "native";
	return backend == SubtitleGridRendererBackend::Skia ? "skia" : "wx";
}

} // namespace aegisub::grid
