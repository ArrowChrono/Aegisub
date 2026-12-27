#pragma once

#include "../motion_track/types.h"
#include "../video_analysis/blur_measurement.h"
#include "../video_analysis/ncc.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace aegisub::plane_edit {

enum class SeedTexture : std::uint8_t { Unknown, Weak, SingleDirection, Sufficient };

struct PlanarTrackerConfig {
	double ncc_min = 0.65;
	double residual_max = 22.0;
	int max_iterations = 35;
	int max_samples = 16384;
	double max_corner_step = 48.0;
	double min_area_ratio_per_step = 0.5;
	double max_area_ratio_per_step = 2.0;
	double max_occlusion_fraction = 0.35;
	double max_rotation_per_step = 0.35;
};

class PlanarTrackerBackend final : public motion_track::TrackerBackend {
	public:
	explicit PlanarTrackerBackend(motion_track::TrackModel model, bool track_defocus = false);
	PlanarTrackerBackend(motion_track::TrackModel model, PlanarTrackerConfig config);
	[[nodiscard]] motion_track::TrackModel Model() const override;
	[[nodiscard]] std::string_view Name() const noexcept override;
	motion_track::TrackStatus Reset(motion_track::TrackerSeed const& seed) override;
	motion_track::TrackStepResult Step(motion_track::TrackStepRequest const& request) override;

	[[nodiscard]] video_analysis::GrayView Template(int level = 0) const noexcept;
	[[nodiscard]] video_analysis::PixelRows Support(int level = 0) const;
	[[nodiscard]] SeedTexture Texture() const noexcept { return texture_; }
	void RefreshTemplate(video_analysis::GrayView image, int x, int y, double alpha);

	private:
	SeedTexture BuildLevels();
	void BuildBlurredTemplates();
	SeedTexture texture_ = SeedTexture::Unknown;
	struct Fit;
	struct Point {
		double x, y, value;
		std::size_t block;
		std::array<double, 8> gradient;
	};
	struct Level {
		video_analysis::GrayPatch pixels;
		std::vector<video_analysis::PixelRange> rows;
		std::vector<Point> points;
		std::size_t blocks = 0;
	};
	motion_track::TrackFailureReason SolveCandidate(Fit& work, motion_track::TrackStepRequest const& request,
		std::array<double, 9>& h, Level const*& reference);
	motion_track::TrackModel model_;
	PlanarTrackerConfig config_;
	bool track_defocus_ = false;
	std::optional<video_analysis::Reference> defocus_reference_;
	std::vector<Level> blurred_;
	std::vector<Level> levels_;
	double texture_balance_ = 0;
};
} // namespace aegisub::plane_edit
