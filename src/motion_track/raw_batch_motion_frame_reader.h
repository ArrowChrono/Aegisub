#pragma once

#include "frame_reader.h"
#include "../async_video_provider.h"

#include <functional>
#include <utility>

namespace aegisub::motion_track {

// The caller holds a provider lease for RunAnalyze. Only the owned gray
// patch leaves the synchronous batch, never a borrowed decoder frame.
class RawBatchMotionFrameReader final : public MotionFrameReader {
	AsyncVideoProvider& provider;
	RawVideoIdentity identity;
	std::function<void(char const *, double)> observe_duration;
	FrameReadResult Read(RawFrameAccess& access, int frame, RoiRect roi, GrayPatch& out) const;

public:
	RawBatchMotionFrameReader(AsyncVideoProvider& provider, RawVideoIdentity identity,
		std::function<void(char const *, double)> observe_duration = {})
	: provider(provider), identity(identity), observe_duration(std::move(observe_duration)) {}

	FrameReadResult FetchGray(int frame, RoiRect roi, GrayPatch& out) override;
	std::vector<DecodedFrame> ReadReverseWindow(FrameInterval range, std::function<bool()> const& stop,
		std::uint64_t workspace_bytes) override;
};

} // namespace aegisub::motion_track
