#pragma once

#include <cstdint>
#include <string_view>

namespace aegisub::ass {
// The editor and renderer adapters supply their own precision and empty arguments.
// A reset positions the clock without advancing it. All other syllables consume time.
struct KaraokeInterval {
	std::int64_t start_ms;
	std::int64_t end_ms;
};

[[nodiscard]] constexpr KaraokeInterval AdvanceKaraoke(int previous_end_ms, std::int64_t value_ms, bool absolute) {
	if (absolute) {
		return {.start_ms = value_ms, .end_ms = value_ms};
	}
	return {.start_ms = previous_end_ms, .end_ms = previous_end_ms + value_ms};
}

[[nodiscard]] constexpr bool IsKaraokeSweep(std::string_view name) noexcept {
	return name == "K" || name == "kf";
}
}