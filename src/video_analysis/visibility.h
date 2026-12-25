#pragma once

#include <functional>
#include <span>

namespace aegisub::video_analysis {

struct FadeObservation {
	double ms, level, weight = 1;
};
struct FadeRamp {
	int visible = -1, zero = -1, full = -1;
	double confidence = 0;
};
// Ordered outside to inside, with time increasing in that direction.
FadeRamp FitRamp(std::span<FadeObservation const> samples, int plateau, std::function<bool()> const& cancelled = {});

struct CurveFit {
	bool detected = false;
	int outer_index = -1;
	int inner_index = -1;
	double confidence = 0.0;
};

/// Fit an absent -> fade -> fully-visible curve. Samples must be ordered from
/// the outside of the candidate range toward the fully-visible anchor range;
/// the final plateau_samples entries must be confirmed fully-visible samples.
CurveFit FitVisibilityCurve(std::span<double const> samples, int plateau_samples);

struct PlateauReference {
	bool valid = false;
	double level = 0.0;
	double level_band = 0.0;
	double spread_limit = 0.0;
};

PlateauReference BuildPlateauReference(std::span<double const> platform_samples);

/// Return the first sample of the earliest consecutive window statistically
/// indistinguishable from a known fully-visible platform, or -1 if none is
/// confirmed. The reference platform determines the temporal noise band.
int FindConfirmedPlateauStart(
	std::span<double const> samples,
	PlateauReference const& platform,
	int confirmation_samples);

int FindConfirmedPlateauStart(
	std::span<double const> samples,
	std::span<double const> platform_samples,
	int confirmation_samples);

} // namespace aegisub::video_analysis
