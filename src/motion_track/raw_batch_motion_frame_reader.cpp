#include "raw_batch_motion_frame_reader.h"
#include "../video_analysis/gray_convert.h"

#include <algorithm>
#include <chrono>

namespace aegisub::motion_track {
namespace {
FrameReadResult BatchFailure(RawVideoBatchResult const& batch) {
	switch (batch.status) {
		case RawVideoBatchStatus::ProviderChanged: return {.status = FrameReadStatus::ProviderChanged, .message = "provider changed"};
		case RawVideoBatchStatus::FrameUnavailable: return {.status = FrameReadStatus::FrameUnavailable, .message = "frame unavailable"};
		case RawVideoBatchStatus::DecodeError: return {.status = FrameReadStatus::DecodeError, .message = "decode failed"};
		default: return {.status = FrameReadStatus::Error, .message = batch.message};
	}
}
}

FrameReadResult RawBatchMotionFrameReader::Read(RawFrameAccess& access, int frame, RoiRect roi, GrayPatch& out) const {
	using Clock = std::chrono::steady_clock;
	auto const start = observe_duration ? Clock::now() : Clock::time_point{};
	video_analysis::RawBgraView view;
	auto read = access.FetchBgra(frame, view);
	if (read.status == FrameReadStatus::Ok) {
		if (video_analysis::BgraToGray(AsBgraView(view), roi, out)) {
			out.frame = frame;
		}
		else {
			read.status = FrameReadStatus::FrameUnavailable;
		}
	}
	if (observe_duration) {
		observe_duration("motion.decode_crop", std::chrono::duration<double, std::milli>(Clock::now() - start).count());
	}
	if (read.status == FrameReadStatus::Error) {
		read.status = FrameReadStatus::DecodeError;
	}
	return read;
}

FrameReadResult RawBatchMotionFrameReader::FetchGray(int frame, RoiRect roi, GrayPatch& out) {
	FrameReadResult read;
	auto const batch = provider.RunRawVideoBatch(identity, [&](RawFrameAccess& access) {
		read = Read(access, frame, roi, out);
		return RawVideoBatchStatus::Completed;
	});
	return batch.status == RawVideoBatchStatus::Completed ? read : BatchFailure(batch);
}

std::vector<DecodedFrame> RawBatchMotionFrameReader::ReadReverseWindow(FrameInterval range, std::function<bool()> const& stop,
	std::uint64_t workspace_bytes) {
	if (range.first < 0 || range.last <= range.first || range.last >= identity.frame_count || identity.width <= 0 || identity.height <= 0) {
		return {};
	}
	// Tight gray rows share the budget with the tracking pyramids. The
	// provider owns its separate decoder scratch frame.
	constexpr int budget = 64 * 1024 * 1024;
	if (workspace_bytes >= budget) {
		return {};
	}
	int const available = budget - static_cast<int>(workspace_bytes);
	int const count = std::min({32, available / identity.width / identity.height, range.last - range.first + 1});
	if (count < 2) {
		return {};
	}
	std::vector<DecodedFrame> frames(count);
	auto const batch = provider.RunRawVideoBatch(identity, [&](RawFrameAccess& access) {
		int frame = range.last - count + 1;
		for (auto& slot : frames) {
			if (stop && stop()) {
				frames.clear();
				return RawVideoBatchStatus::Completed;
			}
			// A failed low frame must not hide later frames consumed before it.
			slot.read = Read(access, frame++, {.w = identity.width, .h = identity.height}, slot.image);
		}
		return RawVideoBatchStatus::Completed;
	});
	if (batch.status != RawVideoBatchStatus::Completed) {
		frames.clear();
		frames.push_back({.read = BatchFailure(batch)});
	}
	return frames;
}
} // namespace aegisub::motion_track
