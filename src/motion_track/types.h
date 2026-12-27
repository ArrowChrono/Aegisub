#pragma once

// Frozen sample layout for the translation tracking slice: later slices may
// only add fields, never repurpose them.

#include "../geometry/perspective_quad_geometry.h"
#include "../video_analysis/frame.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace aegisub::motion_track {

using video_analysis::GrayPatch;
using video_analysis::GrayView;
using video_analysis::RoiRect;

struct FrameInterval {
	int first = -1;
	int last = -1; // inclusive
};

enum class AnalyzeStopReason : std::uint8_t {
	None,
	Completed,
	UserCanceled,
	ConsecutiveFailures,
	ProviderChanged,
	FrameUnavailable,
	DecodeError,
	Error,
};

enum class TrackStatus : std::int32_t {
	Ok = 0,
	Failed = 1,
	InvalidInput = 2,
	Unsupported = 3,
	Missing = 4,
};

enum class TrackModel : std::int32_t {
	Translation = 1,
	Similarity = 2,
	Homography = 3,
	Affine = 4,
};

// Config key "Apply Mode" stores this value directly.
enum class ApplyMode : std::int32_t {
	Compact = 0, // default
	Exact = 1,
};

// Only meaningful while status == Failed; diagnostics/logging only, never an
// input to Apply decisions.
enum class TrackFailureReason : std::int32_t {
	None = 0,
	NccLow,
	ResidualHigh,
	Offscreen,
	JumpTooLarge, // per-step pose bound violated (similarity model)
	AmbiguousPeak, // competing NCC peak: repetitive texture in the ROI
};

enum class TrackDirection : std::uint8_t {
	Forward = 0,
	Backward = 1,
	Bidirectional = 2,
};

struct TrackTransform {
	std::array<double, 9> matrix{
		1.0, 0.0, 0.0,
		0.0, 1.0, 0.0,
		0.0, 0.0, 1.0};
};

// The published transform maps storage offsets from the origin seed center
// to destination offsets from that same center, including projective division.
// center_x/y are absolute storage pixel-center coordinates of the ROI center.
struct TrackSample {
	int frame = -1;
	TrackModel model = TrackModel::Translation;
	TrackStatus status = TrackStatus::Missing;
	TrackFailureReason failure = TrackFailureReason::None; // only when Failed
	double confidence = 0.0;     // NCC peak [0,1]; display/export only — failure
	                             // decisions use the individual metric thresholds
	/// Median |template - window| at the accepted match, in the same
	/// lower-median convention the backend's residual gate is calibrated
	/// against (held and fade-held steps included). Display/export only.
	double residual = 0.0;
	TrackTransform transform;
	double center_x = 0.0;
	double center_y = 0.0;
	/// Fade visibility against the seed template: the least-squares contrast
	/// slope clamped to [0, 2] (1.0 = full contrast, -> 0 = faded out);
	/// -1.0 = not measured on this sample (fade detection off, or the window
	/// at the reported position fell outside the fetched crop). Seed samples
	/// report 1.0 -- the template is its own fully-visible reference.
	/// Display/export metric for the fade slice (naming follows the
	/// video_analysis visibility semantics); never an acceptance input.
	double fade_visibility = -1.0;
	// Planar diagnostics only. Negative values indicate an unmeasured step.
	double texture_balance = -1;
	double inlier_fraction = -1;
	// Additional Gaussian width in storage pixels. Negative means unmeasured.
	double defocus = -1;
};

struct SimilarityPose {
	double center_x, center_y;
	double a, b; // linear part [a, -b; b, a]
};

struct TrackStepRequest {
	int frame = -1;
	GrayView image; // valid for the duration of the call
	int image_origin_x = 0;
	int image_origin_y = 0;
	double search_center_x = 0.0; // storage pixel-center, last accepted for Similarity
	double search_center_y = 0.0;
	// Previous accepted center-relative planar warp, normalized to matrix[8]=1.
	// Translation is supplied by search_center_x/y; matrix[2] and [5] are zero.
	TrackTransform init_transform;
	// A search hint only. Step limits always refer to the accepted shape.
	std::optional<SimilarityPose> prediction;
};

struct TrackStepResult {
	int frame = -1;
	TrackStatus status = TrackStatus::Missing;
	TrackFailureReason failure = TrackFailureReason::None; // only when Failed
	double confidence = 0.0;
	double residual = 0.0;
	// Maps backend-seed-centered offsets to current-center-relative offsets.
	// Identity for translation, s*R for similarity, a full projective matrix
	// for homography. Translation entries are zero and matrix[8] is one;
	// the session composes the reseed base and the absolute center separately.
	TrackTransform transform;
	double candidate_center_x = 0.0; // absolute storage; session normalizes
	double candidate_center_y = 0.0; // into a TrackSample
	/// Contrast slope of the measured window against the seed template,
	/// clamped to [0, 2]; -1.0 = not measured this step. Set on fade-held
	/// steps (the fade gate's slope), on fade recovery steps (the probe
	/// slope that ended the hold) and on every accepted plain step (the
	/// slope at its accepted match position -- the phase B full curve);
	/// -1.0 survives only where measurement is impossible or fade detection
	/// is off.
	double fade_visibility = -1.0;
	// Planar diagnostics only. Negative values indicate an unmeasured step.
	double texture_balance = -1;
	double inlier_fraction = -1;
	// Additional Gaussian width in storage pixels. Negative means unmeasured.
	double defocus = -1;
};

struct TrackerSeed {
	TrackModel model = TrackModel::Translation;
	RoiRect roi;
	GrayView template_gray; // valid only during the Reset call; Reset must copy
	int seed_frame = -1;
	// Storage-space pixel boundaries, clockwise. Absence selects the entire crop.
	std::optional<perspective::Quad> region;
};

class TrackerBackend {
public:
	virtual ~TrackerBackend() = default;

	[[nodiscard]] virtual TrackModel Model() const = 0;

	// Valid for the backend's lifetime; snapshot publishers must copy.
	[[nodiscard]] virtual std::string_view Name() const noexcept = 0;

	// Copies template pixels into backend-owned storage. Models not supported
	// by this backend return Unsupported; invalid views return InvalidInput.
	virtual TrackStatus Reset(TrackerSeed const& seed) = 0;

	// One estimate per call; no unbounded retries inside the backend.
	virtual TrackStepResult Step(TrackStepRequest const& request) = 0;

	/// Signals that a new direction arm of a bidirectional run is about to
	/// step through the shared backend instance. Implementations must drop
	/// per-arm tracking state (last match, held window, fade state machine)
	/// while keeping the template and configuration, so the previous arm's
	/// history cannot leak into the new arm's first steps. The default does
	/// nothing (stateless backends).
	virtual void BeginDirectionArm() {}
};

// Samples must be sorted by frame. Returns nullptr when the frame is absent.
TrackSample const* FindSample(
	std::vector<TrackSample> const& samples, int frame);

} // namespace aegisub::motion_track
