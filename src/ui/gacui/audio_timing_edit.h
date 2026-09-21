#pragma once

#include <cstdint>

namespace aegisub::gacui {

enum class AudioTimingEditKind { Start,
								 End,
								 Range,
								 Translate };

// A pointer gesture describes physical markers, not a replacement time range
// for every selected row. original_* remain fixed until the next begin event.
struct AudioTimingEdit {
	AudioTimingEditKind kind = AudioTimingEditKind::Range;
	std::int64_t original_start = 0;
	std::int64_t original_end = 0;
	std::int64_t start = 0;
	std::int64_t end = 0;
	std::int64_t target_ms = 0;
	bool selected = false;
	bool coincident = false;
	bool begin = false;
	bool finish = false;
};

}
