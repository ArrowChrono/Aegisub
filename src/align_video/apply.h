#pragma once
#include "../ass_time_projection.h"
#include "../video_analysis/auto_blur.h"
namespace aegisub::align_video {
struct Options {
	bool timing = false, fade = false, blur = false, outline = false, round = false;
	double scale = 1;
	std::optional<int> fill_layer;
};
video_analysis::LayerPlan OutlineLayers(AssFile const& file, AssDialogue const& source, AssFadeTiming timing, bool apply_timing);
video_analysis::Output Plan(AssFile& file, AssDialogue const& source, AssFadeTiming timing, std::span<video_analysis::Sample const> samples, Options options);
}
