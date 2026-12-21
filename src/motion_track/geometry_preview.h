#pragma once

#include "apply_source.h"
#include "../ass/output_optimization.h"
#include "../ass_file.h"

namespace aegisub::motion_track {
struct GeometryErrorSample {
	ass::Target target;
	double pixels = 0;
	int frame = -1;
	size_t corners = 0;
};
struct GeometryCopy {
	ApplyMode mode;
	std::unique_ptr<AssFile> document;
	std::uintmax_t bytes;
	size_t events;
	std::vector<GeometryErrorSample> errors;
};
struct GeometryPreview {
	// Preferred copy first. An empty list means retain the original.
	std::vector<GeometryCopy> verified;
};
// Detached model comparisons only. No installation or change to export grants.
GeometryPreview PreviewGeometry(AssFile& file, MotionTrackApplySource& source, ApplyPlanInput input,
								ass::LanguageTargets targets, ass::OutputRank rank);
}
