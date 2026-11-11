#pragma once

#include "motion_track/apply_plan.h"
#include "motion_track/session.h"
#include "presentation/presentation_contract.h"

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aegisub::gacui {

struct VideoMotionTrackRequest {
	motion_track::SessionDomains domains;
	motion_track::RoiRect roi;
	motion_track::TrackDirection direction = motion_track::TrackDirection::Bidirectional;
	motion_track::TrackModel model = motion_track::TrackModel::Translation;
	bool template_refresh = true;
	int seed_frame = -1;
	std::uint64_t source_generation = 0;
	std::uint64_t timing_revision = 0;
	std::uint64_t target_identity = 0;
	std::optional<std::uint64_t> continue_job;
};

struct VideoMotionTrackEvent {
	std::uint64_t job_id = 0;
	std::uint64_t source_generation = 0;
	std::uint64_t timing_revision = 0;
	std::uint64_t target_identity = 0;
	bool terminal = false;
	bool continued = false;
	motion_track::RoiRideAnchor roi_anchor;
	int done = 0;
	int total = 0;
	std::shared_ptr<const motion_track::MotionTrackSnapshot> snapshot;
	motion_track::AnalyzeStopReason stop_reason = motion_track::AnalyzeStopReason::None;
	std::exception_ptr error;
};

using VideoMotionTrackCallback = std::function<void(VideoMotionTrackEvent)>;

struct MotionTrackDocumentCapture {
	std::uint64_t identity = 0;
	presentation::Revision revision = 0;
	motion_track::FrameInterval decode_interval;
	std::vector<int> target_ids;
};

}
