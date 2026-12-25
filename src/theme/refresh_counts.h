#pragma once

namespace aegisub::theme {
// GUI-thread diagnostics for the wx boundary's inactive-scheme assertion.
struct RefreshCounts {
	unsigned grid_palette = 0, editor_styles = 0, toolbar = 0, audio_cache = 0;
	bool operator==(RefreshCounts const&) const = default;
};
inline thread_local RefreshCounts *refresh_probe = nullptr;
}
