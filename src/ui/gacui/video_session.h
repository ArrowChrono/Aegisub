#pragma once

#include "video_property_update.h"

#include "media_open_contract.h"
#include "async_video_provider.h"
#include "ui_services.h"
#include "video_render_packet.h"
#include "video_session_core_ops.h"
#include "visual_text_edit.h"
#include "motion_track_workflow.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

class AssFile;
struct AssFileCommitDetails;
class VideoProvider;
struct SecondarySubtitlePacketStream;
namespace agi {
class BackgroundRunner;
}

namespace aegisub::gacui {

struct VideoOpenProgress {
	std::string title;
	std::string message;
	std::optional<double> fraction;
};

struct VideoSourceChoice {
	agi::SingleChoiceInteractionRequest request;
	int selection = 0;
};

struct VideoKeyPointScanCompletion {
	KeyPointRangeScanRequest request;
	std::uint64_t source_generation = 0;
	std::uint64_t timing_revision = 0;
	std::optional<KeyPointRangeScanResult> result;
	std::exception_ptr error;
};

using VideoKeyPointScanCallback = std::function<void(VideoKeyPointScanCompletion)>;

enum class SceneChangeOutcome { NotStarted,
								Cancelled,
								Failed,
								Generated,
								CacheLoaded };

enum class VideoSessionDeliveryStage : std::uint8_t { Requested,
													  Accepted,
													  ReusedAccepted,
													  RejectedBeforeUpload,
													  RejectedAfterUpload };

struct VideoSessionDeliveryEvent {
	VideoSessionDeliveryStage stage = VideoSessionDeliveryStage::Requested;
	std::chrono::steady_clock::time_point timestamp;
	std::uint64_t source_generation = 0;
	std::uint64_t current_source_generation = 0;
	std::uint64_t frame_revision = 0;
	int frame_number = -1;
	int requested_frame = -1;
	double time_ms = 0.0;
	VideoRenderDeliveryVersion version;
	bool frame_pending = false;
	bool playback_request_pending = false;
};

struct VideoSessionSnapshot {
	bool loaded = false;
	bool opening = false;
	bool scenechange_available = false;
	bool scenechange_pending = false;
	bool keypoint_pending = false;
	bool motion_track_pending = false;
	std::uint64_t motion_track_job_id = 0;
	VideoOpenProgress motion_track_progress;
	VideoOpenProgress keypoint_progress;
	VideoOpenProgress scenechange_progress;
	std::string scenechange_error;
	SceneChangeOutcome scenechange_outcome = SceneChangeOutcome::NotStarted;
	std::uint64_t open_revision = 0;
	std::uint64_t source_generation = 0;
	// Accepted upload identity, not proof that the host has drawn the frame.
	std::uint64_t frame_revision = 0;
	std::optional<VideoRenderDeliveryVersion> submitted_frame_version;
	std::optional<VideoRenderDeliveryVersion> accepted_frame_version;
	std::uint64_t timing_revision = 0;
	std::uint64_t keyframe_revision = 0;
	bool frame_pending = false;
	bool playback_request_pending = false;
	int desired_playback_frame = -1;
	std::string last_frame_error;
	agi::fs::path path;
	agi::fs::path opening_path;
	agi::fs::path timecodes_file;
	agi::fs::path keyframes_file;
	int width = 0;
	int height = 0;
	int frame_count = 0;
	int requested_frame = -1;
	int displayed_frame = -1;
	std::string selected_provider;
	std::vector<VideoSourceChoice> source_choices;
	std::string decoder_name;
	std::uint64_t subtitle_full_sync_count = 0;
	std::uint64_t subtitle_incremental_sync_count = 0;
	std::uint64_t subtitle_incremental_row_count = 0;
	bool subtitles_pending = false;
	bool subtitles_ready = false;
	std::string subtitles_provider;
	std::uint64_t subtitle_renderer_revision = 0;
	std::string subtitles_error;
	video_session_ops::OpenedVideoSummary summary;
	media_open::MediaOpenResult last_open;
	VideoOpenProgress progress;
};

struct VideoSessionCallbacks {
	std::function<void(VideoSessionSnapshot const&)> on_state_changed;
	std::function<void(VideoRenderPacket, double)> on_frame_ready;
	std::function<void(std::string const&)> on_error;
	// Reply may be retained by a nonmodal UI. Cancellation releases the worker
	// without needing the UI to reply; late or duplicate replies are harmless.
	std::function<void(agi::SingleChoiceInteractionRequest const&,
					   std::function<void(std::optional<int>)>)>
		on_choice;
	std::function<void()> on_timecodes_changing;
	std::function<void(bool, std::function<void(bool)>)> on_scenechange_confirmation;
};

struct VideoSessionDetails {
	agi::vfr::Framerate fps;
	SourceFrameOutputMode output_mode;
	std::string native_format;
	SourceFrameColorMetadata render_color;
	SourceFrameColorMetadata source_color;
	std::string render_matrix;
	std::string source_matrix;
	std::string warning;
};

// A source-creation seam permits deterministic slow-open/decode tests while
// exercising the real AsyncVideoProvider and shared session operations.
using VideoSessionSourceFactory = std::function<std::unique_ptr<VideoProvider>(
	media_open::MediaOpenRequest const&, agi::BackgroundRunner *,
	std::shared_ptr<agi::SingleChoiceInteractionSink>)>;

// Which subtitles-provider preference the session's renderer follows. Main
// previews keep the legacy Subtitle/Provider contract with fallback; secondary
// subtitle previews honor an explicit Video/Secondary Subtitles/Provider
// selection strictly (no silent fallback) and follow the main preference while
// that option is empty.
enum class VideoSessionSubtitleProviderPolicy { Main,
												SecondarySubtitles };

// All public operations and callbacks belong to the UI thread. Opening and
// retiring providers run on an owned worker; frame requests use the existing
// AsyncVideoProvider. Keep AppRuntime dispatch alive through Shutdown, then
// drain its UI queue before destroying the runtime.
class VideoSession {
	struct Impl;
	std::shared_ptr<Impl> impl;

	public:
	explicit VideoSession(VideoSessionCallbacks callbacks = {}, VideoSessionSourceFactory source_factory = {},
						  VideoSessionSubtitleProviderPolicy subtitle_provider_policy = VideoSessionSubtitleProviderPolicy::Main);
	~VideoSession();
	VideoSession(VideoSession const&) = delete;
	VideoSession& operator=(VideoSession const&) = delete;

	// Reopening supersedes any pending open. Failure/cancellation preserve the
	// previously accepted provider and image. An empty preference means Auto.
	void Open(agi::fs::path path, std::string preferred_provider = {});
	void LoadTimecodes(agi::fs::path path);
	void SaveTimecodes(agi::fs::path const& path) const;
	void CloseTimecodes();
	void LoadKeyframes(agi::fs::path path);
	void SaveKeyframes(agi::fs::path const& path) const;
	void CloseKeyframes();
	void GenerateSceneChangeKeyframes(bool reuse_cache = false);
	void CancelSceneChangeKeyframes();
	bool FindKeyPointRange(KeyPointRangeScanRequest request, VideoKeyPointScanCallback callback);
	void CancelKeyPointRange();
	[[nodiscard]] std::optional<std::uint64_t> AnalyzeMotionTrack(VideoMotionTrackRequest request, VideoMotionTrackCallback callback);
	[[nodiscard]] bool CanAnalyzeMotionTrack() const;
	void CancelMotionTrack(std::uint64_t job_id);
	void ResetMotionTrack();
	void Seek(int frame);
	// Playback does not supersede its in-flight decode: intermediate clock
	// targets coalesce and the latest target is requested after acceptance.
	void RequestPlaybackFrame(int frame);
	void CancelPlaybackFrames();
	// Copies payload before returning; nullptr clears the overlay. Updates require
	// live document/row identities to reject stale edits; cancellation and close
	// use only owned payload so the source may already be destroyed. The latest
	// snapshot survives video replacement; renderer initialization gets an
	// independent worker snapshot while edits use the provider's content gate.
	void SetSubtitles(AssFile const *subtitles);
	void SetBitmapSubtitles(std::shared_ptr<const SecondarySubtitlePacketStream> stream);
	void UpdateSubtitles(AssFile const *document, AssFileCommitDetails const& details, VideoSubtitleUpdateOptions options = {});
	bool BeginVisualPreview(AssFile const *document, std::uint64_t interaction_id);
	bool UpdateVisualPreview(std::span<VisualTextEdit const> cumulative_edits, VideoSubtitleUpdateOptions options);
	void EndVisualPreview(AssFile const *document, VideoSubtitleUpdateOptions options);
	void CancelVisualPreview();
	void CancelOpen();
	void Close();
	// Idempotent terminal shutdown. Joins workers without requiring UI callbacks;
	// a decoder that cannot interrupt an in-flight native call may delay the join.
	void Shutdown();
	void SetDeliveryObserver(std::function<void(VideoSessionDeliveryEvent const&)> observer);
	[[nodiscard]] VideoSessionSnapshot const& Snapshot() const;
	[[nodiscard]] std::optional<VideoSessionDetails> Details() const;
	[[nodiscard]] std::optional<VideoPropertyUpdateInput> PropertyUpdateInput(AssFile const *file, VideoResolutionMismatchMode mode) const;
	// Sampling a colour out of the video needs the geometry that maps a displayed
	// point onto storage pixels, and the unsubtitled frame the provider decoded so
	// a pick never reads a baked-in subtitle. The frame time is taken from the
	// session's own timecodes.
	[[nodiscard]] std::optional<SourceFrameGeometry> FrameGeometry() const;
	[[nodiscard]] std::shared_ptr<VideoFrame> RawFrame(int frame);
};

}
