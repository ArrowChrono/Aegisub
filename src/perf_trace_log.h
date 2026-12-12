#pragma once

#include <cstdint>
#include <source_location>
#include <sstream>

namespace perf_trace {

/// Performance-only records share the trace buffer and bypass the synchronous
/// application log. Capture the event time before formatting its fields.
class FrameLog final {
	std::int64_t timestamp;
	char const *section;
	std::source_location source;
	std::ostringstream message;

	public:
	explicit FrameLog(char const *section, std::source_location source = std::source_location::current());
	~FrameLog();
	FrameLog(FrameLog const&) = delete;
	FrameLog& operator=(FrameLog const&) = delete;

	std::ostream& stream() { return message; }
};

}
