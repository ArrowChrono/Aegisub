// Copyright (c) 2026, Aegisub Project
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

#include "export_framerate_transform.h"

#include "ass_time_projection.h"

#include <libaegisub/ass/time.h>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace {
int checked_time(int64_t value) {
	if (!std::in_range<int>(value))
		throw std::overflow_error("Export time is outside the supported range");
	return static_cast<int>(value);
}

int round_centiseconds(int64_t ms) {
	return checked_time((ms + (ms < 0 ? -5 : 5)) / 10);
}
}

int TransformFrameBoundaryTimeForExport(
	agi::vfr::Framerate const& source,
	agi::vfr::Framerate const& destination,
	int time_ms,
	agi::vfr::Time boundary) {
	int frame = source.CheckedFrameAtTime(time_ms, boundary);
	return destination.CheckedTimeAtFrame(frame, boundary);
}

int TransformFrameInstantTimeForExport(
	agi::vfr::Framerate const& source,
	agi::vfr::Framerate const& destination,
	int time_ms) {
	return TransformFrameBoundaryTimeForExport(source, destination, time_ms, agi::vfr::EXACT);
}

AssFramerateTransform BuildAssFramerateTransform(
	agi::vfr::Framerate const& source,
	agi::vfr::Framerate const& destination,
	int start_ms,
	int end_ms,
	AssTimeOutputMode time_output_mode) {
	AssFramerateTransform result;
	result.new_start_ms = TransformFrameBoundaryTimeForExport(source, destination, start_ms, agi::vfr::START);
	result.new_end_ms = TransformFrameBoundaryTimeForExport(source, destination, end_ms, agi::vfr::END);
	// ASS-relative tags are anchored to the serialized dialogue interval, so use
	// the same explicit output strategy that will write the dialogue boundaries.
	auto const old_output = GetAssDialogueTimesForOutput(
		agi::Time(start_ms),
		agi::Time(end_ms),
		time_output_mode,
		&source);
	auto const new_output = GetAssDialogueTimesForOutput(
		agi::Time(result.new_start_ms),
		agi::Time(result.new_end_ms),
		time_output_mode,
		&destination);
	result.old_ass_start_ms = old_output.first;
	result.old_ass_end_ms = old_output.second;
	result.new_ass_start_ms = new_output.first;
	result.new_ass_end_ms = new_output.second;
	return result;
}

int TransformRelativeStartTagTimeForExport(
	agi::vfr::Framerate const& source,
	agi::vfr::Framerate const& destination,
	AssFramerateTransform const& transform,
	int relative_ms) {
	int old_absolute_ms = checked_time(int64_t{transform.old_ass_start_ms} + relative_ms);
	int new_absolute_ms = TransformFrameInstantTimeForExport(source, destination, old_absolute_ms);
	int value = checked_time(int64_t{new_absolute_ms} - transform.new_ass_start_ms);
	if (value == 0 && relative_ms != 0)
		value = 1;
	return value;
}

int TransformRelativeEndTagTimeForExport(
	agi::vfr::Framerate const& source,
	agi::vfr::Framerate const& destination,
	AssFramerateTransform const& transform,
	int relative_ms) {
	int old_absolute_ms = checked_time(int64_t{transform.old_ass_end_ms} - relative_ms);
	int new_absolute_ms = TransformFrameInstantTimeForExport(source, destination, old_absolute_ms);
	return checked_time(int64_t{transform.new_ass_end_ms} - new_absolute_ms);
}

int TransformKaraokeDurationForExport(
	agi::vfr::Framerate const& source,
	agi::vfr::Framerate const& destination,
	AssFramerateTransform const& transform,
	int duration_cs,
	int& old_accumulated_cs,
	int& new_accumulated_cs) {
	if (duration_cs == 0) return 0;
	int old_boundary = checked_time(int64_t{old_accumulated_cs} + duration_cs);
	int old_absolute_end_ms = checked_time(transform.old_ass_start_ms + old_boundary * 10LL);
	int new_absolute_end_ms = TransformFrameInstantTimeForExport(source, destination, old_absolute_end_ms);
	int new_boundary = std::max(0, round_centiseconds(int64_t{new_absolute_end_ms} - transform.new_ass_start_ms));
	int value = checked_time(std::max<int64_t>(0, int64_t{new_boundary} - new_accumulated_cs));
	old_accumulated_cs = old_boundary;
	new_accumulated_cs += value;
	return value;
}

int TransformKaraokeStartForExport(
	agi::vfr::Framerate const& source,
	agi::vfr::Framerate const& destination,
	AssFramerateTransform const& transform,
	int start_cs,
	int& old_accumulated_cs,
	int& new_accumulated_cs) {
	if (start_cs == 0) {
		old_accumulated_cs = new_accumulated_cs = 0;
		return 0;
	}
	int old_absolute_start_ms = checked_time(transform.old_ass_start_ms + start_cs * 10LL);
	int new_absolute_start_ms = TransformFrameInstantTimeForExport(source, destination, old_absolute_start_ms);
	int value = round_centiseconds(int64_t{new_absolute_start_ms} - transform.new_ass_start_ms);
	old_accumulated_cs = start_cs;
	new_accumulated_cs = value;
	return value;
}
