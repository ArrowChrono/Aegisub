#include "raw_batch_motion_frame_reader.h"
#include "../video_analysis/gray_convert.h"

#include <chrono>

namespace aegisub::motion_track {
FrameReadResult RawBatchMotionFrameReader::FetchGray(int frame, RoiRect roi, GrayPatch& out) {
	auto batch = provider.RunRawVideoBatch(identity, [&](RawFrameAccess& access) {
		using Clock = std::chrono::steady_clock;
		auto const start = observe_duration ? Clock::now() : Clock::time_point{};
		video_analysis::RawBgraView view;
		auto read = access.FetchBgra(frame, view);
		if (read.status == FrameReadStatus::Ok) {
			if (video_analysis::BgraToGray(AsBgraView(view), roi, out))
				out.frame = frame;
			else
				read.status = FrameReadStatus::FrameUnavailable;
		}
		if (observe_duration)
			observe_duration("motion.decode_crop", std::chrono::duration<double, std::milli>(Clock::now() - start).count());
		switch (read.status) {
			case FrameReadStatus::Ok: return RawVideoBatchStatus::Completed;
			case FrameReadStatus::FrameUnavailable: return RawVideoBatchStatus::FrameUnavailable;
			case FrameReadStatus::ProviderChanged: return RawVideoBatchStatus::ProviderChanged;
			default: return RawVideoBatchStatus::DecodeError;
		}
	});
	switch (batch.status) {
		case RawVideoBatchStatus::Completed: return {.status = FrameReadStatus::Ok};
		case RawVideoBatchStatus::ProviderChanged: return {.status = FrameReadStatus::ProviderChanged, .message = "provider changed"};
		case RawVideoBatchStatus::FrameUnavailable: return {.status = FrameReadStatus::FrameUnavailable, .message = "frame unavailable"};
		case RawVideoBatchStatus::DecodeError: return {.status = FrameReadStatus::DecodeError, .message = "decode failed"};
		default: return {.status = FrameReadStatus::Error, .message = "batch failed"};
	}
}
} // namespace aegisub::motion_track
