// Copyright (c) 2010, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

/// @file vfr.cpp
/// @brief Framerate handling of all sorts
/// @ingroup libaegisub video_input

#include "libaegisub/vfr.h"

#include "libaegisub/charset.h"
#include "libaegisub/format.h"
#include "libaegisub/io.h"
#include "libaegisub/line_iterator.h"

#include <algorithm>
#include <boost/interprocess/streams/bufferstream.hpp>
#include <boost/multiprecision/cpp_int.hpp>
#include <cmath>
#include <iterator>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace {
static const int64_t default_denominator = 1000000000;
using agi::line_iterator;
using namespace agi::vfr;
using boost::multiprecision::int256_t;

template <class Integer>
int checked_int(Integer const& value) {
	if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max())
		throw std::overflow_error("Frame/time conversion is outside the supported range");
	return static_cast<int>(value);
}

/// @brief Verify that timecodes monotonically increase
/// @param timecodes List of timecodes to check
void validate_timecodes(std::vector<int> const& timecodes) {
	if (timecodes.size() <= 1)
		throw InvalidFramerate("Must have at least two timecodes to do anything useful");
	if (!is_sorted(timecodes.begin(), timecodes.end()))
		throw InvalidFramerate("Timecodes are out of order");
	if (timecodes.front() == timecodes.back())
		throw InvalidFramerate("Timecodes are all identical");
}

/// @brief Shift timecodes so that frame 0 starts at time 0
/// @param timecodes List of timecodes to normalize
void normalize_timecodes(std::vector<int> &timecodes) {
	if (int front = timecodes.front())
		std::for_each(timecodes.begin(), timecodes.end(), [=](int &tc) { tc -= front; });
}

// A "start,end,fps" line in a v1 timecode file
struct TimecodeRange {
	int start;
	int end;
	double fps;
	bool operator<(TimecodeRange const& cmp) const { return start < cmp.start; }
};

/// @brief Parse a single line of a v1 timecode file
/// @param str Line to parse
/// @return The line in TimecodeRange form, or TimecodeRange() if it's a comment
TimecodeRange v1_parse_line(std::string const& str) {
	if (str.empty() || str[0] == '#') return TimecodeRange();

	boost::interprocess::ibufferstream ss(str.data(), str.size());
	TimecodeRange range;
	char comma1 = 0, comma2 = 0;
	ss >> range.start >> comma1 >> range.end >> comma2 >> range.fps;
	if (ss.fail() || comma1 != ',' || comma2 != ',' || !ss.eof())
		throw MalformedLine(str);
	if (range.start < 0 || range.end < 0)
		throw InvalidFramerate("Cannot specify frame rate for negative frames.");
	if (range.end < range.start)
		throw InvalidFramerate("End frame must be greater than or equal to start frame");
	// The inclusive range needs a trailing timestamp, and the count must fit in int.
	if (range.end > std::numeric_limits<int>::max() - 2) {
		throw InvalidFramerate("Override range contains too many frames");
	}
	if (!std::isfinite(range.fps) || range.fps <= 0.) {
		throw InvalidFramerate("FPS must be greater than zero");
	}
	if (range.fps > 1000.)
		// This is our limitation, not mkvmerge's
		// mkvmerge uses nanoseconds internally
		throw InvalidFramerate("FPS must be at most 1000");
	return range;
}

/// @brief Parse a v1 timecode file
/// @param      file      Iterator of lines in the file
/// @param      line      Header of file with assumed fps
/// @param[out] timecodes Vector filled with frame start times
/// @param[out] last      Unrounded time of the last frame
/// @return Assumed fps scaled by default_denominator
int64_t v1_parse(line_iterator<std::string> file, std::string line, std::vector<int> &timecodes, int64_t &last) {
	double fps = atof(line.substr(7).c_str());
	if (!std::isfinite(fps) || fps < 1. / default_denominator) {
		throw InvalidFramerate("Assumed FPS must be at least one unit of the timebase");
	}
	if (fps > 1000.) throw InvalidFramerate("Assumed FPS must not be greater than 1000");

	std::vector<TimecodeRange> ranges;
	for (auto const& line : file) {
		auto range = v1_parse_line(line);
		if (range.fps != 0)
			ranges.push_back(range);
	}

	std::sort(begin(ranges), end(ranges));

	constexpr double time_limit = std::numeric_limits<int>::max() + 0.5;
	auto for_each_span = [&](auto visit) {
		int frame = 0;
		auto span = [&](int end, double rate) {
			if (frame == end) {
				return;
			}
			if (rate < 1000. / time_limit) {
				throw InvalidFramerate("Frame duration exceeds the supported time range");
			}
			visit(end - frame, 1000. / rate);
			frame = end;
		};
		for (auto const& range : ranges) {
			if (frame > range.start) {
				throw InvalidFramerate("Override ranges must not overlap");
			}
			span(range.start, fps);
			span(range.end + 1, range.fps);
		}
	};
	auto checked_phase = [fps](double time) {
		double const phase = time * fps * default_denominator;
		// INT64_MAX rounds up to 2^63 in double, so the upper bound is exclusive.
		if (phase >= 0x1p63) {
			throw InvalidFramerate("Timecode phase exceeds the supported range");
		}
		return static_cast<int64_t>(phase);
	};

	// Round durations down to binary ticks before reserving. All tick counts
	// within the time limit fit exactly in double, so this lower bound cannot
	// reject a valid file due to differences between multiplication and repeated addition.
	double min_time = 0.;
	for_each_span([&](int count, double duration) {
		constexpr double ticks_per_ms = 0x1p22; // 53 significant bits minus 31 for milliseconds
		min_time += count * std::floor(duration * ticks_per_ms) / ticks_per_ms;
		if (min_time >= time_limit) {
			throw InvalidFramerate("Timecode exceeds the supported time range");
		}
	});
	checked_phase(min_time);

	if (!ranges.empty()) {
		timecodes.reserve(ranges.back().end + 2);
	}
	double time = 0.;
	timecodes.push_back(0);
	for_each_span([&](int count, double duration) {
		for (int i = 0; i < count; ++i) {
			time += duration;
			if (time >= time_limit) {
				throw InvalidFramerate("Timecode exceeds the supported time range");
			}
			timecodes.push_back(static_cast<int>(time + 0.5));
		}
	});
	last = checked_phase(time);
	return int64_t(fps * default_denominator);
}
}

namespace agi { namespace vfr {
Framerate::Framerate(double fps)
: denominator(default_denominator)
, numerator(int64_t(fps * denominator))
{
	if (fps < 0.) throw InvalidFramerate("FPS must be greater than zero");
	if (fps > 1000.) throw InvalidFramerate("FPS must not be greater than 1000");
	timecodes.push_back(0);
}

Framerate::Framerate(int64_t numerator, int64_t denominator, bool drop)
: denominator(denominator)
, numerator(numerator)
{
	if (numerator <= 0 || denominator <= 0)
		throw InvalidFramerate("Numerator and denominator must both be greater than zero");
	if (numerator / denominator > 1000) throw InvalidFramerate("FPS must not be greater than 1000");
	this->drop = drop && numerator % denominator != 0;
	timecodes.push_back(0);
}

void Framerate::SetFromTimecodes() {
	constexpr int64_t phase_per_interval = default_denominator * 1000;
	constexpr int64_t max_intervals = std::numeric_limits<int64_t>::max() / phase_per_interval;
	if (timecodes.size() > max_intervals + 1)
		throw InvalidFramerate("Too many timecodes for the frame mapping");
	validate_timecodes(timecodes);
	if (int64_t{timecodes.back()} - timecodes.front() > std::numeric_limits<int>::max())
		throw InvalidFramerate("Normalized timecodes exceed the supported range");
	normalize_timecodes(timecodes);
	denominator = default_denominator;
	last = static_cast<int64_t>(timecodes.size() - 1) * phase_per_interval;
	numerator = last / timecodes.back();
}

Framerate::Framerate(std::vector<int> timecodes)
: timecodes(std::move(timecodes))
{
	SetFromTimecodes();
}

Framerate::Framerate(std::initializer_list<int> timecodes)
: timecodes(timecodes)
{
	SetFromTimecodes();
}

FramerateState Framerate::GetState() const {
	return {.numerator = numerator, .denominator = denominator, .last = last, .timecodes = timecodes, .drop = drop};
}

Framerate Framerate::FromState(FramerateState state) {
	if (state.numerator < 0 || state.denominator <= 0 ||
		state.denominator > std::numeric_limits<int64_t>::max() / 1000 ||
		state.last > std::numeric_limits<int64_t>::max() - state.numerator / 2 ||
		state.last < 0 || state.timecodes.empty() || state.timecodes.front() != 0 ||
		!std::ranges::is_sorted(state.timecodes) ||
		(state.timecodes.size() == 1 && state.last != 0) ||
		(state.timecodes.size() > 1 && state.timecodes.back() == 0) ||
		(state.numerator == 0 && (state.last != 0 || state.timecodes.size() != 1)))
		throw InvalidFramerate("Invalid serialized frame mapping");
	Framerate result;
	result.numerator = state.numerator;
	result.denominator = state.denominator;
	result.last = state.last;
	result.timecodes = std::move(state.timecodes);
	result.drop = state.drop;
	return result;
}

Framerate::Framerate(fs::path const& filename)
: denominator(default_denominator)
{
	auto file = agi::io::Open(filename);
	auto encoding = agi::charset::Detect(filename);
	auto line = *line_iterator<std::string>(*file, encoding);
	if (line == "# timecode format v2") {
		copy(line_iterator<int>(*file, encoding), line_iterator<int>(), back_inserter(timecodes));
		SetFromTimecodes();
		return;
	}
	if (line == "# timecode format v1" || line.substr(0, 7) == "Assume ") {
		if (line[0] == '#')
			line = *line_iterator<std::string>(*file, encoding);
		numerator = v1_parse(line_iterator<std::string>(*file, encoding), line, timecodes, last);
		return;
	}

	throw UnknownFormat(line);
}

void Framerate::Save(fs::path const& filename, int length) const {
	agi::io::SaveWith(filename, [&](std::ostream& out) {
		out << "# timecode format v2\n";
		std::ranges::copy(timecodes, std::ostream_iterator<int>(out, "\n"));
		for (int written = static_cast<int>(timecodes.size()); written < length; ++written)
			out << TimeAtFrame(written) << '\n';
	});
}

// All arithmetic, including offsets and the final midpoint, stays in the
// selected signed domain until the public entry point handles its result.
struct Framerate::Mapping {
	// With either 1 ms offset, the product is at most 2^62 and the unit
	// below 2^47. Subtract the nonnegative phase last, before division.
	static constexpr int time_limit = 1 << 25;
	static bool FitsRate(Framerate const& rate) {
		return (rate.numerator | rate.denominator) < (int64_t{1} << 37);
	}

	static bool FitsFrame(Framerate const& rate, int64_t ms) {
		return ms > -time_limit && ms < time_limit && FitsRate(rate);
	}

	// At most 2^22 adjacent frames times 1000 times a 30-bit denominator
	// leaves room for rounding, phase and the difference between neighbors.
	static constexpr int frame_limit = 1 << 22;
	static constexpr int64_t denominator_limit = int64_t{1} << 30;
	static bool FitsTimestamp(Framerate const& rate, auto frame) {
		return frame > -frame_limit && frame < frame_limit && rate.denominator < denominator_limit &&
			(rate.last | rate.numerator) < (int64_t{1} << 60);
	}

	// Keep native inputs in registers across the lookup call and borrow wide values.
	template <class Integer>
	using Input = std::conditional_t<std::is_same_v<Integer, int64_t>, int64_t, Integer const&>;

	// Keep int and int64_t entry points distinct so MSVC can inline the native
	// formulas in both callers. Widen before applying any adjacent offset.
	template <class Integer, class Source>
	static Integer Frame(Framerate const& rate, Source ms_input, Time type) {
		Integer const time(ms_input);
		// END is EXACT one millisecond earlier. START is the following frame.
		// Past a single zero timestamp the tail's ceil division minus one
		// reduces to a floor. Leave adjusted time zero in the table.
		if (rate.timecodes.size() == 1 && time > 1 && time < time_limit && FitsRate(rate)) {
			Integer const ms = time - (type != EXACT);
			Integer const frame = (ms * rate.numerator + ((rate.numerator - 1) >> 1)) / (Integer(1000) * rate.denominator);
			return frame + (type == START);
		}
		return Lookup<Integer>(rate, time, type);
	}

	template <class Integer>
	static Integer Lookup(Framerate const& rate, Input<Integer> time, Time type);

	template <class Integer>
	static Integer Extrapolate(Framerate const& rate, Input<Integer> ms, Time type);

	template <class Integer>
	[[nodiscard]] static Integer TailTime(Framerate const& rate, Integer const& offset) {
		return (offset * 1000 * rate.denominator + rate.last + (rate.numerator >> 1)) / rate.numerator;
	}

	template <class Integer>
	[[nodiscard]] static Integer ExactTime(Framerate const& rate, Integer const& frame) {
		auto const& times = rate.timecodes;
		if (frame < 0) return frame * rate.denominator * 1000 / rate.numerator;
		Integer const size(times.size());
		if (frame < size) return times[static_cast<size_t>(frame)];
		return TailTime<Integer>(rate, frame - size + 1);
	}

	template <class Integer, class Source>
	[[nodiscard]] static Integer Timestamp(Framerate const& rate, Source frame_input, Time type) {
		Integer frame(frame_input);
		if (type == EXACT) return ExactTime(rate, frame);
		if (type == START) --frame;
		Integer const left = ExactTime(rate, frame);
		auto const right = ExactTime<Integer>(rate, frame + 1);
		return left + (right - left + 1) / 2;
	}

	// Boost's conversion to a signed built-in type can saturate. Keep the low
	// bits explicitly to match C++20 integer narrowing, including negative values.
	static int Narrow(int256_t const& value) {
		return static_cast<int>(static_cast<uint32_t>(value & UINT32_MAX));
	}

	static int64_t ShortTable(std::vector<int> const& times, int ms, Time type);
	static int64_t WideFrame(Framerate const& rate, int64_t ms, Time type);
	static int WideTime(Framerate const& rate, int frame, Time type);
};

template <class Integer>
Integer Framerate::Mapping::Lookup(Framerate const& rate, Input<Integer> time, Time type) {
	Integer const ms = time - (type != EXACT);
	auto const& times = rate.timecodes;
	if (ms >= 0 && ms <= times.back()) {
		// Frame zero qualifies. Keep the last qualifying timestamp in a
		// window whose length does not depend on the comparison result.
		int const target = static_cast<int>(ms);
		auto const *first = times.data();
		auto count = times.size();
		if (count < 16) return ShortTable(times, target, type);
		while (count > 32) {
			auto const half = count / 2;
			if (first[half] <= target) first += half;
			count -= half;
		}
		// The first and last 16 entries cover the entire remaining window.
		if (first[count - 16] <= target) first += count - 16;
		if (first[8] <= target) first += 8;
		if (first[4] <= target) first += 4;
		if (first[2] <= target) first += 2;
		if (first[1] <= target) ++first;
		return Integer(first - times.data()) + (type == START);
	}
	if constexpr (std::is_same_v<Integer, int64_t>) {
		if (!FitsFrame(rate, time)) return WideFrame(rate, time, type);
	}
	return Extrapolate<Integer>(rate, ms, type);
}

int64_t Framerate::Mapping::ShortTable(std::vector<int> const& times, int ms, Time type) {
	return std::upper_bound(times.begin() + 1, times.end(), ms) - times.begin() - 1 + (type == START);
}

template <class Integer>
Integer Framerate::Mapping::Extrapolate(Framerate const& rate, Input<Integer> ms, Time type) {
	Integer frame;
	if (ms < 0)
		frame = (ms * rate.numerator / rate.denominator - 999) / 1000;
	else {
		Integer const unit = Integer(1000) * rate.denominator;
		frame = ((ms + 1) * rate.numerator - rate.numerator / 2 + (unit - 1) - rate.last) / unit + Integer(rate.timecodes.size()) - 2;
	}
	return frame + (type == START);
}

// Keep multiprecision temporaries off the common path's stack.
int64_t Framerate::Mapping::WideFrame(Framerate const& rate, int64_t ms, Time type) {
	return Narrow(Frame<int256_t>(rate, ms, type));
}

int Framerate::Mapping::WideTime(Framerate const& rate, int frame, Time type) {
	return Narrow(Timestamp<int256_t>(rate, int64_t{frame}, type));
}

int Framerate::FrameAtTime(int ms, Time type) const {
	return static_cast<int>(Mapping::Frame<int64_t>(*this, ms, type));
}

int Framerate::TimeAtFrame(int frame, Time type) const {
	if (!numerator) return 0;
	if (type == EXACT) {
		if (static_cast<size_t>(frame) < timecodes.size()) return timecodes[frame];
		// A single timestamp has zero phase. Even INT64_MAX / 2 fits
		// beside the largest product (1000 * 2^52) in this branch.
		if (timecodes.size() == 1 && static_cast<unsigned>(frame) < Mapping::frame_limit && denominator < Mapping::denominator_limit)
			return static_cast<int>(Mapping::TailTime<int64_t>(*this, frame));
	}
	if (!Mapping::FitsTimestamp(*this, frame))
		return Mapping::WideTime(*this, frame, type);
	return static_cast<int>(Mapping::Timestamp<int64_t>(*this, frame, type));
}

int Framerate::CheckedFrameAtTime(int64_t ms, Time type) const {
	// Select the width before Lookup can enter the ordinary narrowing fallback.
	if (Mapping::FitsFrame(*this, ms))
		return checked_int(Mapping::Frame<int64_t>(*this, ms, type));
	return checked_int(Mapping::Frame<int256_t>(*this, ms, type));
}

int Framerate::CheckedTimeAtFrame(int64_t frame, Time type) const {
	if (!numerator) return 0;
	if (Mapping::FitsTimestamp(*this, frame))
		return checked_int(Mapping::Timestamp<int64_t>(*this, frame, type));
	return checked_int(Mapping::Timestamp<int256_t>(*this, frame, type));
}

void Framerate::SmpteAtFrame(int frame, int *h, int *m, int *s, int *f) const {
	frame = std::max(frame, 0);
	int ifps = (int)ceil(FPS());

	if (drop && denominator == 1001 && numerator % 30000 == 0) {
		// NTSC skips the first two frames of every minute except for multiples
		// of ten. For multiples of NTSC, simply multiplying the number of
		// frames skips seems like the most sensible option.
		const int drop_factor = int(numerator / 30000);
		const int one_minute = 60 * 30 * drop_factor - drop_factor * 2;
		const int ten_minutes = 60 * 10 * 30 * drop_factor - drop_factor * 18;
		const int ten_minute_groups = frame / ten_minutes;
		const int last_ten_minutes  = frame % ten_minutes;

		frame += ten_minute_groups * 18 * drop_factor;
		frame += (last_ten_minutes - 2 * drop_factor) / one_minute * 2 * drop_factor;
	}

	// Non-integral frame rates other than NTSC aren't supported by SMPTE
	// timecodes, but the user has asked for it so just give something that
	// resembles a valid timecode which is no more than half a frame off
	// wallclock time
	else if (drop && ifps != FPS()) {
		frame = int(frame / FPS() * ifps + 0.5);
	}

	*h = frame / (ifps * 60 * 60);
	*m = (frame / (ifps * 60)) % 60;
	*s = (frame / ifps) % 60;
	*f = frame % ifps;
}

void Framerate::SmpteAtTime(int ms, int *h, int *m, int *s, int *f) const {
	SmpteAtFrame(FrameAtTime(ms), h, m, s, f);
}

int Framerate::FrameAtSmpte(int h, int m, int s, int f) const {
	int ifps = (int)ceil(FPS());

	if (drop && denominator == 1001 && numerator % 30000 == 0) {
		const int drop_factor = int(numerator / 30000);
		const int one_minute = 60 * 30 * drop_factor - drop_factor * 2;
		const int ten_minutes = 60 * 10 * 30 * drop_factor - drop_factor * 18;

		const int ten_m = m / 10;
		m = m % 10;

		// The specified frame doesn't actually exist so skip forward to the
		// next frame that does
		if (m != 0 && s == 0 && f < 2 * drop_factor)
			f = 2 * drop_factor;

		return h * ten_minutes * 6 + ten_m * ten_minutes + m * one_minute + s * ifps + f;
	}
	else if (drop && ifps != FPS()) {
		int frame = (h * 60 * 60 + m * 60 + s) * ifps + f;
		return int((double)frame / ifps * FPS() + 0.5);
	}

	return (h * 60 * 60 + m * 60 + s) * ifps + f;
}

int Framerate::TimeAtSmpte(int h, int m, int s, int f) const {
	return TimeAtFrame(FrameAtSmpte(h, m, s, f));
}

std::pair<int64_t, int64_t> Framerate::FPSFraction() const {
	if (numerator <= 0 || denominator <= 0)
		return {0, 1};

	int64_t n = numerator;
	int64_t d = denominator;
	int64_t g = std::gcd(n, d);
	return {n / g, d / g};
}

std::string Framerate::FPSDescription() const {
	if (!IsLoaded())
		return "0.000 fps";

	// Double ctor, v1 Assume, and v2 averages store FPS against den=1e9. Show those
	// (and all VFR averages) as decimals so 23.976 is not rewritten as 2997/125.
	if (IsVFR())
		return format("VFR, avg %.3f fps", FPS());
	if (denominator == default_denominator)
		return format("%.3f fps", FPS());

	auto [n, d] = FPSFraction();
	return format("%d/%d (%.3f fps)", n, d, FPS());
}

} }
