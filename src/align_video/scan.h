#pragma once
#include <functional>
#include <vector>
#include "../video_analysis/blur_measurement.h"
class AsyncVideoProvider;
namespace agi::vfr {
class Framerate;
}
enum class KeyPointRangeScanStatus {
	Success,
	InvalidRequest,
	FrameUnavailable,
	Cancelled,
	AnchorMismatch
};

struct KeyPointRangeScanRequest {
	int frame = -1;
	int x = 0;
	int y = 0;
	unsigned char r = 0;
	unsigned char g = 0;
	unsigned char b = 0;
	unsigned char tolerance = 0;
	int scan_step = 2;
	int bounds_tolerance = 5;
	bool detect_fade = false;
	int max_fade_frames = 0;
	bool detect_blur = false;
	agi::vfr::Framerate const *clock = nullptr;
	// Callbacks are borrowed for one synchronous scan. Cancellation is
	// also checked inside the provider batch and must not wait for the UI.
	std::function<bool()> cancelled;
	std::function<void(int)> stage;
	std::function<void(int, int)> progress;
};

struct KeyPointRangeScanResult {
	KeyPointRangeScanStatus status = KeyPointRangeScanStatus::InvalidRequest;
	std::vector<aegisub::video_analysis::Sample> blur;
	int left = -1;
	int right = -1;
	int strict_left = -1;
	int strict_right = -1;
	int fade_in_end = -1;
	int fade_out_start = -1;
	bool fade_in_detected = false;
	bool fade_out_detected = false;
	double fade_in_confidence = 0.0;
	double fade_out_confidence = 0.0;
};

namespace aegisub::align_video {
KeyPointRangeScanResult Scan(AsyncVideoProvider& provider, KeyPointRangeScanRequest const& request);
}
