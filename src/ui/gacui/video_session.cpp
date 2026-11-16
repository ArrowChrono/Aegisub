#include "video_session.h"
#include "localization.h"

#include "ass_file.h"
#include "ass_dialogue.h"
#include "async_video_provider.h"
#include "include/aegisub/subtitles_provider.h"
#include "include/aegisub/video_provider.h"
#include "options.h"
#include "secondary_subtitle_decoder.h"
#include "mkv_wrap.h"
#include "ui_dispatch.h"
#include "video_provider_manager.h"
#include "video_session_ops.h"
#include "video_subtitle_update_policy.h"
#include "scenechange_keyframe_cache.h"
#include "motion_track/raw_batch_motion_frame_reader.h"
#include "motion_track/similarity_backend.h"
#include "motion_track/planar_backend.h"

#include <libaegisub/access.h>
#include <libaegisub/background_runner.h>
#include <libaegisub/exception.h>
#include <libaegisub/keyframe.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/path.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace aegisub::gacui {
namespace {

class OpenProgressRunner final : public agi::BackgroundRunner, public agi::ProgressSink {
	std::stop_token stop;
	VideoOpenProgress progress;
	std::function<void(VideoOpenProgress)> publish;

	public:
	OpenProgressRunner(std::stop_token stop, std::function<void(VideoOpenProgress)> publish)
		: stop(std::move(stop)), publish(std::move(publish)) {}

	void Run(std::function<void(agi::ProgressSink *)> task) override {
		if (IsCancelled())
			throw agi::UserCancelException(_("Video opening cancelled"));
		task(this);
		if (IsCancelled())
			throw agi::UserCancelException(_("Video opening cancelled"));
	}
	void SetIndeterminate() override {
		progress.fraction.reset();
		publish(progress);
	}
	void SetTitle(std::string const& title) override {
		progress.title = title;
		publish(progress);
	}
	void SetMessage(std::string const& message) override {
		progress.message = message;
		publish(progress);
	}
	void SetProgress(int64_t current, int64_t total) override {
		progress.fraction = total > 0 ? std::optional(std::clamp(static_cast<double>(current) / static_cast<double>(total), 0.0, 1.0)) : std::nullopt;
		publish(progress);
	}
	void Log(std::string const& message) override { SetMessage(message); }
	bool IsCancelled() override { return stop.stop_requested(); }
};

class OpenChoiceSink final : public agi::SingleChoiceInteractionSink {
	struct Reply {
		std::mutex mutex;
		std::condition_variable_any changed;
		bool answered = false;
		std::optional<int> choice;
	};
	std::stop_token stop;
	agi::ui::WeakLifetime lifetime;
	decltype(VideoSessionCallbacks::on_choice) request_choice;
	std::vector<VideoSourceChoice> source_choices;

	public:
	OpenChoiceSink(std::stop_token stop, agi::ui::WeakLifetime lifetime, decltype(request_choice) request_choice)
		: stop(std::move(stop)), lifetime(std::move(lifetime)), request_choice(std::move(request_choice)) {}

	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const& request) override {
		if (stop.stop_requested() || !request_choice)
			return {};
		auto reply = std::make_shared<Reply>();
		agi::ui::MainAsyncIfAlive(lifetime, [reply, request, callback = request_choice, stop = stop] {
			if (stop.stop_requested())
				return;
			callback(request, [reply, count = request.choices.size()](std::optional<int> choice) {
				std::scoped_lock lock(reply->mutex);
				if (reply->answered)
					return;
				reply->choice = choice && *choice >= 0 && std::cmp_less(*choice, count) ? choice : std::nullopt;
				reply->answered = true;
				reply->changed.notify_all();
			});
		});
		std::unique_lock lock(reply->mutex);
		if (!reply->changed.wait(lock, stop, [&] { return reply->answered; }))
			return {};
		if (stop.stop_requested() || !reply->choice)
			return {};
		source_choices.push_back({.request = request, .selection = *reply->choice});
		return reply->choice;
	}

	std::vector<VideoSourceChoice> TakeSourceChoices() { return std::move(source_choices); }
};

}

struct VideoSession::Impl : std::enable_shared_from_this<Impl> {
	struct MotionOperation {
		AsyncVideoProvider *provider = nullptr;
		RawVideoIdentity raw_identity;
		VideoMotionTrackRequest request;
		std::uint64_t id = 0;
		std::uint64_t epoch = 0;
		std::stop_source cancellation;
		std::shared_ptr<motion_track::VideoProviderLeaseState> lease = motion_track::VideoProviderLeaseState::Create();
		motion_track::VideoProviderLeaseState::Handle handle;
		VideoMotionTrackCallback callback;
		std::mutex publication_mutex;
		VideoMotionTrackEvent progress;
		VideoMotionTrackEvent completion;
		bool progress_queued = false;
		bool completed = false;
		std::atomic<bool> invalidated = false;
		bool continued = false;
		motion_track::RoiRideAnchor roi_anchor;
	};
	struct OpenOperation {
		media_open::MediaOpenRequest request;
		std::stop_source cancellation;
		std::uint64_t generation = 0;
		std::mutex progress_mutex;
		VideoOpenProgress progress;
		bool progress_queued = false;
	};
	struct CompletedOpen {
		video_session_ops::VideoProviderOpenResult opened;
		video_session_ops::OpenedVideoSummary summary;
		video_session_ops::PostOpenPlan plan;
		std::vector<VideoSourceChoice> source_choices;
		int width = 0;
		int height = 0;
		int frame_count = 0;
		bool scenechange_available = false;
	};
	struct RendererOperation {
		AsyncVideoProvider *provider = nullptr;
		std::uint64_t generation = 0;
		std::uint64_t revision = 0;
		std::string preferred_provider;
		bool require_preferred_provider = false;
		std::shared_ptr<AssFile> subtitles;
		std::shared_ptr<const SecondarySubtitlePacketStream> bitmap_stream;
		bool enabled = true;
		std::stop_source cancellation;
	};
	struct KeyPointOperation {
		AsyncVideoProvider *provider = nullptr;
		KeyPointRangeScanRequest request;
		std::uint64_t generation = 0;
		std::uint64_t timing_revision = 0;
		std::stop_source cancellation;
		VideoKeyPointScanCallback callback;
	};

	struct SceneChangeOperation {
		enum class Publication : std::uint8_t { Working,
												Cancelled,
												Publishing };
		AsyncVideoProvider *provider = nullptr;
		agi::fs::path path;
		std::uint64_t generation = 0;
		std::uint64_t keyframe_revision = 0;
		bool reuse_cache = false;
		std::stop_source cancellation;
		std::atomic<Publication> publication = Publication::Working;
		std::mutex confirmation_mutex;
		std::condition_variable_any confirmation_changed;
		std::optional<bool> confirmation;
		std::mutex progress_mutex;
		VideoOpenProgress progress;
		bool progress_queued = false;
		void Cancel() {
			auto expected = Publication::Working;
			if (publication.compare_exchange_strong(expected, Publication::Cancelled))
				cancellation.request_stop();
		}
	};

	VideoSessionCallbacks callbacks;
	VideoSessionSourceFactory source_factory;
	VideoSessionSubtitleProviderPolicy subtitle_provider_policy;
	VideoSessionSnapshot snapshot;
	agi::ui::Lifetime lifetime = agi::ui::MakeLifetime();
	std::unique_ptr<AsyncVideoProvider> provider;
	agi::vfr::Framerate provider_timecodes;
	std::vector<int> provider_keyframes;
	std::shared_ptr<OpenOperation> current_open;
	std::uint64_t next_generation = 0;
	std::uint64_t accepted_generation = 0;
	std::uint64_t next_frame_revision = 0;
	std::uint64_t keyframe_revision = 0;
	std::shared_ptr<SceneChangeOperation> current_scenechange;
	std::shared_ptr<KeyPointOperation> current_keypoint;
	std::shared_ptr<MotionOperation> current_motion;
	std::uint64_t next_motion_job = 0;
	std::uint64_t motion_epoch = 0;
	std::unique_ptr<motion_track::MotionTrackSession> retained_motion;
	std::optional<VideoMotionTrackRequest> retained_motion_request;
	std::uint64_t retained_motion_job = 0;
	std::uint64_t retained_motion_epoch = 0;
	std::function<void(VideoSessionDeliveryEvent const&)> delivery_observer;
	bool shut_down = false;
	struct SubtitleRow {
		AssDialogue const *source;
		int source_id;
		AssDialogue *mirror;
	};
	std::unique_ptr<AssFile> subtitles;
	AssFile const *subtitle_source = nullptr;
	std::vector<SubtitleRow> subtitle_rows;
	std::uint64_t visual_interaction_id = 0;
	std::vector<AssDialogueBase> visual_preview_rows;
	std::vector<std::size_t> deferred_subtitle_rows;
	bool deferred_full_subtitle_sync = false;
	bool subtitle_sync_required = false;
	VideoSubtitleUpdateOptions latest_subtitle_options;
	bool subtitles_enabled = false;
	bool renderer_installed = false;
	std::string renderer_preference;
	bool renderer_requires_preference = false;
	std::uint64_t next_renderer_revision = 0;
	agi::signal::Connection subtitle_provider_connection;
	agi::signal::Connection secondary_subtitle_provider_connection;
	std::shared_ptr<const TransientFontSet> renderer_fonts;
	std::shared_ptr<const SecondarySubtitlePacketStream> bitmap_stream;
	std::shared_ptr<const SecondarySubtitlePacketStream> renderer_stream;
	bool bitmap_renderer_may_be_installed = false;
	std::shared_ptr<RendererOperation> current_renderer;

	std::mutex work_mutex;
	std::condition_variable_any work_changed;
	std::shared_ptr<OpenOperation> pending_open;
	std::shared_ptr<RendererOperation> pending_renderer;
	std::shared_ptr<SceneChangeOperation> pending_scenechange;
	std::shared_ptr<KeyPointOperation> pending_keypoint;
	std::shared_ptr<MotionOperation> pending_motion;
	std::vector<std::unique_ptr<AsyncVideoProvider>> retired_providers;
	std::jthread worker;

	Impl(VideoSessionCallbacks callbacks, VideoSessionSourceFactory source_factory, VideoSessionSubtitleProviderPolicy subtitle_provider_policy)
		: callbacks(std::move(callbacks)), source_factory(std::move(source_factory)), subtitle_provider_policy(subtitle_provider_policy) {
		if (!this->source_factory) {
			this->source_factory = [](media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner,
									  std::shared_ptr<agi::SingleChoiceInteractionSink> choices) {
				if (!agi::IsNonFilesystemMediaPath(request.path))
					agi::acs::CheckFileRead(request.path);
				return VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix,
																	  request.preferred_provider.value_or(""), runner, std::move(choices));
			};
		}
		if (config::opt) {
			subtitle_provider_connection = OPT_SUB("Subtitle/Provider", &Impl::OnSubtitleProviderChanged, this);
			if (subtitle_provider_policy == VideoSessionSubtitleProviderPolicy::SecondarySubtitles)
				secondary_subtitle_provider_connection = OPT_SUB("Video/Secondary Subtitles/Provider", &Impl::OnSubtitleProviderChanged, this);
		}
	}

	void StartWorker() {
		worker = std::jthread([this](std::stop_token const& stop) {
			for (;;) {
				std::shared_ptr<OpenOperation> operation;
				std::shared_ptr<RendererOperation> renderer;
				std::shared_ptr<SceneChangeOperation> scenechange;
				std::shared_ptr<KeyPointOperation> keypoint;
				std::shared_ptr<MotionOperation> motion;
				std::vector<std::unique_ptr<AsyncVideoProvider>> retiring;
				{
					std::unique_lock lock(work_mutex);
					work_changed.wait(lock, stop, [&] { return pending_open || pending_renderer || pending_scenechange || pending_keypoint || pending_motion || !retired_providers.empty(); });
					retiring.swap(retired_providers);
					operation = std::move(pending_open);
					renderer = std::move(pending_renderer);
					scenechange = std::move(pending_scenechange);
					keypoint = std::move(pending_keypoint);
					motion = std::move(pending_motion);
				}
				if (motion)
					RunMotion(motion);
				if (!stop.stop_requested() && keypoint)
					RunKeyPoint(keypoint);
				if (!stop.stop_requested() && scenechange)
					RunSceneChange(scenechange);
				// The target of a queued renderer operation can also be retiring.
				// Keep retired providers alive until this worker has skipped or
				// finished their cancelled renderer work.
				if (!stop.stop_requested() && renderer && !renderer->cancellation.stop_requested())
					RunRenderer(renderer);
				// Draining a decoder may block, so never destroy an accepted
				// provider on the UI thread during close or replacement.
				retiring.clear();
				if (stop.stop_requested())
					return;
				if (operation && !operation->cancellation.stop_requested())
					RunOpen(operation);
			}
		});
	}

	void AdvanceKeyframeRevision() { snapshot.keyframe_revision = ++keyframe_revision; }

	void PublishMotionProgress(std::shared_ptr<MotionOperation> const& operation, int done, int total) {
		{
			std::scoped_lock lock(operation->publication_mutex);
			operation->progress = {.job_id = operation->id,
								   .source_generation = operation->request.source_generation,
								   .timing_revision = operation->request.timing_revision,
								   .target_identity = operation->request.target_identity,
								   .continued = operation->continued,
								   .roi_anchor = operation->roi_anchor,
								   .done = done,
								   .total = total,
								   .snapshot = retained_motion->Capture()};
			if (operation->progress_queued)
				return;
			operation->progress_queued = true;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation] {
			auto owner = weak.lock();
			if (!owner)
				return;
			VideoMotionTrackEvent event;
			{
				std::scoped_lock lock(operation->publication_mutex);
				operation->progress_queued = false;
				event = operation->progress;
			}
			if (owner->shut_down || owner->current_motion != operation || operation->invalidated ||
				owner->accepted_generation != event.source_generation || owner->snapshot.timing_revision != event.timing_revision)
				return;
			owner->snapshot.motion_track_progress = {.title = _("Motion Track"),
													 .message = operation->cancellation.stop_requested() ? _("Cancelling...") : _("Tracking..."),
													 .fraction = event.total > 0 ? std::optional<double>(static_cast<double>(event.done) / event.total) : std::nullopt};
			owner->Notify();
			if (owner->shut_down || owner->current_motion != operation || operation->invalidated ||
				owner->accepted_generation != event.source_generation || owner->snapshot.timing_revision != event.timing_revision)
				return;
			if (operation->callback)
				operation->callback(std::move(event));
		});
	}

	void CompleteMotion(std::shared_ptr<MotionOperation> const& operation) {
		if (current_motion != operation)
			return;
		VideoMotionTrackEvent event;
		{
			std::scoped_lock lock(operation->publication_mutex);
			event = operation->completion;
			if (!operation->completed)
				event = {.job_id = operation->id, .source_generation = operation->request.source_generation, .timing_revision = operation->request.timing_revision, .target_identity = operation->request.target_identity, .terminal = true, .stop_reason = motion_track::AnalyzeStopReason::UserCanceled};
		}
		operation->handle.Release();
		current_motion.reset();
		snapshot.motion_track_pending = false;
		snapshot.motion_track_job_id = 0;
		snapshot.motion_track_progress = {};
		auto callback = std::move(operation->callback);
		Notify();
		if (operation->invalidated || shut_down || operation->epoch != motion_epoch || provider.get() != operation->provider ||
			accepted_generation != event.source_generation || snapshot.timing_revision != event.timing_revision) {
			event.snapshot.reset();
			event.stop_reason = motion_track::AnalyzeStopReason::ProviderChanged;
		}
		if (callback)
			callback(std::move(event));
	}

	void RunMotion(std::shared_ptr<MotionOperation> const& operation) {
		namespace mt = motion_track;
		VideoMotionTrackEvent event{.job_id = operation->id, .source_generation = operation->request.source_generation, .timing_revision = operation->request.timing_revision, .target_identity = operation->request.target_identity, .terminal = true};
		auto const& request = operation->request;
		auto same_interval = [](mt::FrameInterval const& a, mt::FrameInterval const& b) { return a.first == b.first && a.last == b.last; };
		bool const continuation = retained_motion && retained_motion_request &&
								  request.continue_job == retained_motion_job && retained_motion_epoch == operation->epoch &&
								  request.source_generation == retained_motion_request->source_generation &&
								  request.timing_revision == retained_motion_request->timing_revision &&
								  request.target_identity == retained_motion_request->target_identity &&
								  request.direction == retained_motion_request->direction && request.model == retained_motion_request->model &&
								  request.domains.search_radius_override == retained_motion_request->domains.search_radius_override &&
								  same_interval(request.domains.decode_interval, retained_motion_request->domains.decode_interval) &&
								  same_interval(request.domains.direction_domain, retained_motion_request->domains.direction_domain);
		operation->continued = continuation;
		event.continued = continuation;
		try {
			if (!continuation)
				retained_motion = std::make_unique<mt::MotionTrackSession>(request.domains, request.roi, request.direction, request.model);
			auto const roi = request.roi;
			operation->roi_anchor = retained_motion->SetBackendSeed(request.seed_frame, roi,
																	roi.x + (roi.w - 1) / 2.0, roi.y + (roi.h - 1) / 2.0);
			event.roi_anchor = operation->roi_anchor;
			mt::TranslationTrackerConfig config;
			config.template_refresh = request.template_refresh;
			std::unique_ptr<mt::TrackerBackend> backend;
			switch (request.model) {
				case mt::TrackModel::Translation: backend = std::make_unique<mt::TranslationTrackerBackend>(config); break;
				case mt::TrackModel::Similarity: backend = std::make_unique<mt::SimilarityTrackerBackend>(); break;
				case mt::TrackModel::Affine:
				case mt::TrackModel::Homography: backend = std::make_unique<mt::PlanarTrackerBackend>(request.model); break;
			}
			class BatchOnlyReader final : public mt::MotionFrameReader {
				mt::FrameReadResult FetchGray(int, mt::RoiRect, mt::GrayPatch&) override {
					throw std::logic_error("Motion tracking requires a provider-owned raw batch");
				}
			} reader;
			mt::AnalyzeRunHooks hooks;
			hooks.user_cancelled = [operation] { return operation->cancellation.stop_requested(); };
			hooks.progress = [this, operation](int done, int total) { PublishMotionProgress(operation, done, total); };
			hooks.run_batch = [operation](std::function<mt::FrameReadResult(mt::MotionFrameReader&)> const& action) {
				if (operation->invalidated)
					return RawVideoBatchStatus::ProviderChanged;
				return operation->provider->RunRawVideoBatch(operation->raw_identity, [&](RawFrameAccess& access) {
											  mt::RawBatchMotionFrameReader reader(access);
											  switch (action(reader).status) {
												  case mt::FrameReadStatus::Ok: return RawVideoBatchStatus::Completed;
												  case mt::FrameReadStatus::ProviderChanged: return RawVideoBatchStatus::ProviderChanged;
												  case mt::FrameReadStatus::FrameUnavailable: return RawVideoBatchStatus::FrameUnavailable;
												  case mt::FrameReadStatus::DecodeError: return RawVideoBatchStatus::DecodeError;
												  case mt::FrameReadStatus::Error: return RawVideoBatchStatus::Error;
											  }
											  throw std::logic_error("Unknown motion frame-read status");
										  })
					.status;
			};
			event.stop_reason = retained_motion->RunAnalyze(reader, *backend, operation->handle, std::move(hooks));
			if (operation->invalidated) {
				retained_motion->Invalidate(mt::AnalyzeStopReason::ProviderChanged, _("The video or timecodes changed during tracking."));
				event.stop_reason = mt::AnalyzeStopReason::ProviderChanged;
			}
			event.snapshot = retained_motion->Capture();
			retained_motion_request = request;
			retained_motion_job = operation->id;
			retained_motion_epoch = operation->epoch;
		}
		catch (...) {
			operation->handle.Release();
			event.error = std::current_exception();
			event.stop_reason = mt::AnalyzeStopReason::Error;
			if (retained_motion) {
				retained_motion->Invalidate(mt::AnalyzeStopReason::Error, _("Motion tracking failed."));
				event.snapshot = retained_motion->Capture();
			}
			retained_motion_request.reset();
		}
		{
			std::scoped_lock lock(operation->publication_mutex);
			event.done = operation->progress.done;
			event.total = operation->progress.total;
			operation->completion = std::move(event);
			operation->completed = true;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation] {
			if (auto owner = weak.lock())
				owner->CompleteMotion(operation);
		});
	}

	std::optional<std::uint64_t> AnalyzeMotion(VideoMotionTrackRequest request, VideoMotionTrackCallback callback) {
		namespace mt = motion_track;
		auto const& domain = request.domains;
		auto const& roi = request.roi;
		bool const known_model = request.model == mt::TrackModel::Translation || request.model == mt::TrackModel::Similarity ||
								 request.model == mt::TrackModel::Affine || request.model == mt::TrackModel::Homography;
		bool const known_direction = request.direction == mt::TrackDirection::Forward ||
									 request.direction == mt::TrackDirection::Backward || request.direction == mt::TrackDirection::Bidirectional;
		if (!known_model || !known_direction || !request.target_identity || domain.decode_interval.first < 0 ||
			domain.decode_interval.last < domain.decode_interval.first || domain.decode_interval.last >= domain.video_frame_count ||
			domain.direction_domain.first < domain.decode_interval.first || domain.direction_domain.last > domain.decode_interval.last ||
			domain.direction_domain.last < domain.direction_domain.first || request.seed_frame < domain.decode_interval.first ||
			request.seed_frame > domain.decode_interval.last || domain.search_radius_override < 0 ||
			mt::CheckDecodeInterval(domain.decode_interval) == mt::RangeCheck::TooLong ||
			roi.w < 8 || roi.h < 8 || roi.w > 512 || roi.h > 512 || roi.x < 0 || roi.y < 0 ||
			static_cast<std::int64_t>(roi.x) + roi.w > domain.storage_width ||
			static_cast<std::int64_t>(roi.y) + roi.h > domain.storage_height)
			throw std::invalid_argument(_("Invalid motion tracking request."));
		if (shut_down || !provider || snapshot.opening || current_motion || current_keypoint || current_scenechange || !callback ||
			request.source_generation != accepted_generation || request.timing_revision != snapshot.timing_revision ||
			domain.storage_width != snapshot.width || domain.storage_height != snapshot.height ||
			domain.video_frame_count != snapshot.frame_count)
			return {};
		CancelPlaybackFrames();
		auto operation = std::make_shared<MotionOperation>();
		operation->provider = provider.get();
		operation->raw_identity = provider->GetRawVideoIdentity();
		operation->request = request;
		operation->id = ++next_motion_job;
		operation->epoch = motion_epoch;
		operation->handle = operation->lease->Acquire();
		operation->callback = std::move(callback);
		current_motion = operation;
		snapshot.motion_track_pending = true;
		snapshot.motion_track_job_id = operation->id;
		snapshot.motion_track_progress = {.title = _("Motion Track"), .message = _("Tracking...")};
		{
			std::scoped_lock lock(work_mutex);
			pending_motion = operation;
		}
		work_changed.notify_one();
		Notify();
		return operation->id;
	}

	void CancelMotion(std::uint64_t job_id) {
		if (current_motion && current_motion->id == job_id) {
			current_motion->cancellation.request_stop();
			snapshot.motion_track_progress.message = _("Cancelling...");
		}
	}

	void ResetMotion() {
		++motion_epoch;
		if (current_motion) {
			current_motion->invalidated = true;
			current_motion->lease->Begin();
			current_motion->cancellation.request_stop();
			snapshot.motion_track_progress.message = _("Cancelling...");
		}
	}

	void Notify() {
		if (!shut_down && callbacks.on_state_changed)
			callbacks.on_state_changed(snapshot);
	}

	void CompleteKeyPoint(std::shared_ptr<KeyPointOperation> const& operation,
						  std::optional<KeyPointRangeScanResult> result, std::exception_ptr error) {
		if (current_keypoint != operation)
			return;
		if (operation->cancellation.stop_requested() || shut_down || provider.get() != operation->provider || accepted_generation != operation->generation || snapshot.timing_revision != operation->timing_revision) {
			result.reset();
			error = std::make_exception_ptr(agi::UserCancelException(_("KeyPoint scan cancelled")));
		}
		current_keypoint.reset();
		snapshot.keypoint_pending = false;
		snapshot.keypoint_progress = {};
		auto callback = std::move(operation->callback);
		Notify();
		if (callback)
			callback({.request = operation->request, .source_generation = operation->generation, .timing_revision = operation->timing_revision, .result = result, .error = error});
	}

	void RunKeyPoint(std::shared_ptr<KeyPointOperation> const& operation) {
		std::optional<KeyPointRangeScanResult> result;
		std::exception_ptr error;
		try {
			OpenProgressRunner runner(operation->cancellation.get_token(), [](VideoOpenProgress const&) {});
			runner.Run([&](agi::ProgressSink *) { result = operation->provider->FindKeyPointRange(operation->request); });
		}
		catch (...) {
			error = std::current_exception();
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation, result, error]() mutable {
			if (auto owner = weak.lock())
				owner->CompleteKeyPoint(operation, result, error);
		});
	}

	bool FindKeyPointRange(KeyPointRangeScanRequest request, VideoKeyPointScanCallback callback) {
		if (shut_down || !provider || snapshot.opening || snapshot.scenechange_pending || current_keypoint || current_motion || !callback)
			return false;
		CancelPlaybackFrames();
		auto operation = std::make_shared<KeyPointOperation>();
		operation->provider = provider.get();
		operation->request = request;
		operation->generation = accepted_generation;
		operation->timing_revision = snapshot.timing_revision;
		operation->callback = std::move(callback);
		current_keypoint = operation;
		snapshot.keypoint_pending = true;
		snapshot.keypoint_progress = {.title = _("Scanning KeyPoint range"), .message = _("Scanning video frames")};
		{
			std::scoped_lock lock(work_mutex);
			pending_keypoint = operation;
		}
		work_changed.notify_one();
		Notify();
		return true;
	}

	void CancelKeyPointRange() {
		if (current_keypoint)
			current_keypoint->cancellation.request_stop();
	}

	void PublishProgress(std::shared_ptr<OpenOperation> const& operation, VideoOpenProgress progress) {
		{
			std::scoped_lock lock(operation->progress_mutex);
			operation->progress = std::move(progress);
			if (operation->progress_queued)
				return;
			operation->progress_queued = true;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation] {
			VideoOpenProgress progress;
			{
				std::scoped_lock lock(operation->progress_mutex);
				progress = operation->progress;
				operation->progress_queued = false;
			}
			if (auto owner = weak.lock(); owner && owner->current_open == operation && !operation->cancellation.stop_requested()) {
				owner->snapshot.progress = std::move(progress);
				owner->Notify();
			}
		});
	}

	void PublishSceneChangeProgress(std::shared_ptr<SceneChangeOperation> const& operation, VideoOpenProgress progress) {
		{
			std::scoped_lock lock(operation->progress_mutex);
			operation->progress = std::move(progress);
			if (operation->progress_queued)
				return;
			operation->progress_queued = true;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation] {
			VideoOpenProgress progress;
			{
				std::scoped_lock lock(operation->progress_mutex);
				progress = operation->progress;
				operation->progress_queued = false;
			}
			if (auto owner = weak.lock(); owner && owner->current_scenechange == operation && !operation->cancellation.stop_requested()) {
				owner->snapshot.scenechange_progress = std::move(progress);
				owner->Notify();
			}
		});
	}

	bool ConfirmSceneChange(std::shared_ptr<SceneChangeOperation> const& operation, bool cache_exists) {
		if (!callbacks.on_scenechange_confirmation)
			return false;
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation, cache_exists] {
			auto owner = weak.lock();
			if (!owner || owner->shut_down || owner->current_scenechange != operation || operation->cancellation.stop_requested())
				return;
			owner->callbacks.on_scenechange_confirmation(cache_exists, [operation](bool accepted) {
				std::scoped_lock lock(operation->confirmation_mutex);
				if (!operation->confirmation.has_value()) {
					operation->confirmation = accepted;
					operation->confirmation_changed.notify_all();
				}
			});
		});
		std::unique_lock lock(operation->confirmation_mutex);
		if (!operation->confirmation_changed.wait(lock, operation->cancellation.get_token(), [&] { return operation->confirmation.has_value(); }))
			return false;
		return !operation->cancellation.stop_requested() && *operation->confirmation;
	}

	void RunSceneChange(std::shared_ptr<SceneChangeOperation> const& operation) {
		SceneChangeOutcome outcome = SceneChangeOutcome::Cancelled;
		std::string error;
		agi::fs::path cache_path;
		std::vector<int> keyframes;
		try {
#ifdef WITH_SCENECHANGE
			auto const stop = operation->cancellation.get_token();
			if (stop.stop_requested())
				throw agi::UserCancelException(_("Keyframe generation cancelled"));
			auto request = operation->provider->PrepareSceneChangeKeyframes();
			if (!request)
				throw std::runtime_error(_("This video cannot generate SceneChange keyframes"));
			cache_path = scenechange::cache::GetFilename(operation->path, request->GetCacheToken());
			bool cache_exists = agi::fs::FileExists(cache_path);
			if (operation->reuse_cache && cache_exists) {
				try {
					keyframes = agi::keyframe::Load(cache_path);
					outcome = SceneChangeOutcome::CacheLoaded;
				}
				catch (agi::Exception const&) {
					scenechange::cache::RemoveInvalid(cache_path);
					cache_exists = false;
				}
				catch (std::exception const&) {
					scenechange::cache::RemoveInvalid(cache_path);
					cache_exists = false;
				}
			}
			if (outcome != SceneChangeOutcome::CacheLoaded) {
				PublishSceneChangeProgress(operation, {.title = _("Generating keyframes"), .message = _("Waiting for confirmation")});
				if (!ConfirmSceneChange(operation, cache_exists))
					throw agi::UserCancelException(_("Keyframe generation cancelled"));
				auto staging_model = cache_path;
				staging_model += ".stage-%%%%%%%%-%%%%%%%%";
				auto const staging = agi::fs::UniquePath(staging_model);
				auto cleanup = agi::make_scope_exit([&] {
					std::error_code ignored;
					std::filesystem::remove(staging, ignored);
				});
				OpenProgressRunner runner(stop, [this, operation](VideoOpenProgress progress) { PublishSceneChangeProgress(operation, std::move(progress)); });
				operation->provider->GenerateSceneChangeKeyframes(*request, staging, &runner);
				keyframes = agi::keyframe::Load(staging);
				auto expected = SceneChangeOperation::Publication::Working;
				if (!operation->publication.compare_exchange_strong(expected, SceneChangeOperation::Publication::Publishing))
					throw agi::UserCancelException(_("Keyframe generation cancelled"));
				agi::fs::Rename(staging, cache_path);
				outcome = SceneChangeOutcome::Generated;
			}
			if (stop.stop_requested() && outcome != SceneChangeOutcome::Generated)
				throw agi::UserCancelException(_("Keyframe generation cancelled"));
			try {
				agi::fs::Touch(cache_path);
				scenechange::cache::Record(cache_path, operation->path);
				scenechange::cache::Clean();
			}
			catch (agi::Exception const& advisory) {
				LOG_W("gacui/scenechange") << advisory.GetMessage();
			}
			catch (std::exception const& advisory) {
				LOG_W("gacui/scenechange") << advisory.what();
			}
#else
			throw std::runtime_error(_("SceneChange support is unavailable"));
#endif
		}
		catch (agi::UserCancelException const&) {
			outcome = SceneChangeOutcome::Cancelled;
		}
		catch (agi::Exception const& failure) {
			error = failure.GetMessage();
			outcome = SceneChangeOutcome::Failed;
		}
		catch (std::exception const& failure) {
			error = failure.what();
			outcome = SceneChangeOutcome::Failed;
		}
		catch (...) {
			error = _("Unknown SceneChange generation error");
			outcome = SceneChangeOutcome::Failed;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation, outcome, error = std::move(error), cache_path = std::move(cache_path), keyframes = std::move(keyframes)]() mutable {
			auto owner = weak.lock();
			if (!owner || owner->shut_down || owner->current_scenechange != operation)
				return;
			owner->current_scenechange.reset();
			owner->snapshot.scenechange_pending = false;
			owner->snapshot.scenechange_progress = {};
			if (outcome == SceneChangeOutcome::CacheLoaded && operation->cancellation.stop_requested())
				outcome = SceneChangeOutcome::Cancelled;
			owner->snapshot.scenechange_outcome = outcome;
			owner->snapshot.scenechange_error = std::move(error);
			if (!operation->cancellation.stop_requested() && owner->accepted_generation == operation->generation && owner->provider.get() == operation->provider && owner->keyframe_revision == operation->keyframe_revision && (outcome == SceneChangeOutcome::Generated || outcome == SceneChangeOutcome::CacheLoaded)) {
				owner->snapshot.summary.keyframes = std::move(keyframes);
				owner->snapshot.keyframes_file = std::move(cache_path);
				owner->AdvanceKeyframeRevision();
				++owner->snapshot.timing_revision;
			}
			owner->Notify();
		});
	}

	void GenerateSceneChangeKeyframes(bool reuse_cache) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		if (!provider || snapshot.opening || !snapshot.scenechange_available || current_keypoint || current_motion)
			return;
		if (current_scenechange)
			current_scenechange->Cancel();
		CancelPlaybackFrames();
		if (!reuse_cache)
			AdvanceKeyframeRevision();
		auto operation = std::make_shared<SceneChangeOperation>();
		operation->provider = provider.get();
		operation->path = snapshot.path;
		operation->generation = accepted_generation;
		operation->keyframe_revision = keyframe_revision;
		operation->reuse_cache = reuse_cache;
		current_scenechange = operation;
		snapshot.scenechange_pending = true;
		snapshot.scenechange_error.clear();
		snapshot.scenechange_outcome = SceneChangeOutcome::NotStarted;
		snapshot.scenechange_progress = {.title = _("Generating keyframes"), .message = _("Preparing SceneChange backend")};
		{
			std::scoped_lock lock(work_mutex);
			pending_scenechange = operation;
		}
		work_changed.notify_one();
		Notify();
	}

	void CancelSceneChangeKeyframes() {
		if (!current_scenechange)
			return;
		current_scenechange->Cancel();
		snapshot.scenechange_progress.message = _("Cancelling keyframe generation");
		Notify();
	}

	void ApplySubtitles(std::span<AssDialogue const *const> changed = {}, bool full = true, VideoSubtitleUpdateOptions options = {}) {
		options.force_current_frame_render = true;
		latest_subtitle_options = options;
		if (!provider || !subtitles)
			return;
		snapshot.frame_pending = true;
		snapshot.playback_request_pending = false;
		if (full || subtitle_sync_required || subtitle_rows.empty()) {
			provider->LoadSubtitles(subtitles.get(), std::move(options));
			++snapshot.subtitle_full_sync_count;
		}
		else {
			AssDialogue const *first[] = {subtitle_rows.front().mirror};
			if (changed.empty())
				changed = first;
			provider->UpdateSubtitles(subtitles.get(), changed, std::move(options));
			++snapshot.subtitle_incremental_sync_count;
			snapshot.subtitle_incremental_row_count += changed.size();
		}
		subtitle_sync_required = false;
	}
	void RunRenderer(std::shared_ptr<RendererOperation> const& operation) {
		std::string error;
		std::string selected_provider;
		bool installed = false;
		try {
			std::unique_ptr<SubtitlesProvider> renderer;
			if (operation->enabled) {
				if (operation->bitmap_stream)
					renderer = secondary_subtitle_decoder::Create(operation->bitmap_stream);
				else {
					SubtitleRenderEnvironment environment;
					environment.preferred_provider = operation->preferred_provider;
					environment.require_preferred_provider = operation->require_preferred_provider;
					environment.transient_fonts = operation->subtitles->GetTransientFonts();
					renderer = SubtitlesProviderFactory::GetProvider(environment);
				}
				if (!renderer)
					throw std::runtime_error(_("No subtitles provider is available"));
				selected_provider = renderer->GetDebugName();
				renderer->LoadSubtitles(operation->subtitles.get());
			}
			if (operation->cancellation.stop_requested())
				return;
			operation->provider->ReplaceSubtitlesProvider(std::move(renderer));
			installed = true;
		}
		catch (agi::Exception const& exception) {
			error = exception.GetMessage();
		}
		catch (std::exception const& exception) {
			error = exception.what();
		}
		catch (std::string const& exception) {
			error = exception;
		}
		catch (...) {
			error = _("Unknown subtitle renderer initialization error");
		}
		if (operation->cancellation.stop_requested())
			return;
		if (!installed && error.empty())
			error = _("The subtitles provider failed to initialize");
		if (!error.empty())
			operation->provider->ReplaceSubtitlesProvider(nullptr);
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation, error = std::move(error), selected_provider = std::move(selected_provider)] {
			auto owner = weak.lock();
			if (!owner || owner->shut_down || owner->current_renderer != operation || owner->accepted_generation != operation->generation)
				return;
			owner->current_renderer.reset();
			owner->renderer_installed = operation->enabled && error.empty();
			owner->bitmap_renderer_may_be_installed = operation->bitmap_stream && error.empty();
			owner->snapshot.subtitles_pending = false;
			owner->snapshot.subtitles_ready = owner->renderer_installed;
			owner->snapshot.subtitles_provider = error.empty() ? selected_provider : "";
			owner->snapshot.subtitle_renderer_revision = operation->revision;
			owner->snapshot.subtitles_error = error.empty() ? "" : FormatTr("Subtitle preview unavailable: {}", error);
			// Edits may have arrived during font discovery. Load only the
			// newest owned snapshot and supersede any pre-installation packet.
			if (!owner->subtitle_sync_required)
				owner->ApplySubtitles({}, true, owner->latest_subtitle_options);
			if (!error.empty() && owner->callbacks.on_error)
				owner->callbacks.on_error(owner->snapshot.subtitles_error);
			if (!owner->shut_down && owner->accepted_generation == operation->generation) {
				if (!owner->subtitle_sync_required) {
					if (owner->snapshot.desired_playback_frame >= 0)
						owner->QueuePlaybackFrame();
					else if (owner->snapshot.displayed_frame < 0)
						owner->RequestFrame(owner->snapshot.requested_frame);
				}
				owner->Notify();
			}
		});
	}

	void PrepareRenderer() {
		if (!provider || (!subtitles_enabled && !bitmap_renderer_may_be_installed))
			return;
		auto fonts = subtitles->GetTransientFonts();
		std::string preference;
		bool require_preference = false;
		// Bitmap decoding has no text-provider preference; its identity must stay
		// stable when either text preference changes.
		if (!bitmap_stream) {
			if (subtitle_provider_policy == VideoSessionSubtitleProviderPolicy::SecondarySubtitles) {
				preference = config::GetStringOptionOrDefault("Video/Secondary Subtitles/Provider", "");
				require_preference = !preference.empty();
			}
			if (preference.empty()) {
				preference = config::GetStringOptionOrDefault("Subtitle/Provider", "libass");
				if (preference.empty())
					preference = "libass";
			}
		}
		if (subtitles_enabled && renderer_stream == bitmap_stream && renderer_fonts == fonts && renderer_preference == preference && renderer_requires_preference == require_preference && (renderer_installed || (current_renderer && current_renderer->enabled) || !snapshot.subtitles_error.empty())) {
			snapshot.subtitles_ready = renderer_installed;
			return;
		}
		if (current_renderer)
			current_renderer->cancellation.request_stop();
		auto operation = std::make_shared<RendererOperation>();
		operation->provider = provider.get();
		operation->generation = accepted_generation;
		operation->revision = ++next_renderer_revision;
		operation->preferred_provider = preference;
		operation->require_preferred_provider = require_preference;
		operation->subtitles = std::make_shared<AssFile>(*subtitles);
		operation->bitmap_stream = bitmap_stream;
		operation->enabled = subtitles_enabled;
		renderer_stream = bitmap_stream;
		bitmap_renderer_may_be_installed = bitmap_renderer_may_be_installed || bitmap_stream != nullptr;
		current_renderer = operation;
		renderer_fonts = std::move(fonts);
		renderer_preference = std::move(preference);
		renderer_requires_preference = require_preference;
		renderer_installed = false;
		snapshot.subtitles_pending = true;
		snapshot.subtitles_ready = false;
		snapshot.subtitles_provider.clear();
		snapshot.subtitles_error.clear();
		{
			std::scoped_lock lock(work_mutex);
			pending_renderer = std::move(operation);
		}
		work_changed.notify_one();
	}

	void OnSubtitleProviderChanged() {
		agi::ui::VerifyAccess();
		if (shut_down)
			return;
		PrepareRenderer();
		Notify();
	}

	void ReplaceSubtitleMirror(AssFile const *document, std::shared_ptr<const SecondarySubtitlePacketStream> stream = {}) {
		bitmap_stream = std::move(stream);
		auto replacement = document ? std::make_unique<AssFile>(*document) : std::make_unique<AssFile>();
		std::vector<SubtitleRow> rows;
		if (document) {
			auto mirror = replacement->Events.begin();
			for (auto const& source : document->Events) {
				mirror->Row = static_cast<int>(rows.size());
				rows.push_back({.source = &source, .source_id = source.Id, .mirror = &*mirror++});
			}
		}
		subtitles = std::move(replacement);
		subtitle_rows = std::move(rows);
		subtitle_source = document;
		subtitles_enabled = document != nullptr || bitmap_stream != nullptr;
		if (!subtitles_enabled) {
			if (current_renderer)
				current_renderer->cancellation.request_stop();
			current_renderer.reset();
			snapshot.subtitles_pending = false;
			snapshot.subtitles_ready = false;
			snapshot.subtitles_error.clear();
		}
		PrepareRenderer();
	}

	void FinishSubtitleUpdate() {
		if (snapshot.desired_playback_frame >= 0)
			QueuePlaybackFrame();
		else if (snapshot.displayed_frame < 0)
			RequestFrame(snapshot.requested_frame);
		Notify();
	}

	void SetSubtitles(AssFile const *document, std::shared_ptr<const SecondarySubtitlePacketStream> stream = {}) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		visual_interaction_id = 0;
		visual_preview_rows.clear();
		deferred_subtitle_rows.clear();
		deferred_full_subtitle_sync = false;
		ReplaceSubtitleMirror(document, std::move(stream));
		ApplySubtitles();
		FinishSubtitleUpdate();
	}

	void SetBitmapSubtitles(std::shared_ptr<const SecondarySubtitlePacketStream> stream) {
		SetSubtitles(nullptr, std::move(stream));
	}

	bool MatchesSubtitleRow(AssDialogue const *line) const {
		if (!line || line->Row < 0 || static_cast<std::size_t>(line->Row) >= subtitle_rows.size())
			return false;
		auto const& row = subtitle_rows[static_cast<std::size_t>(line->Row)];
		return row.source == line && row.source_id == line->Id;
	}

	bool MatchesSubtitleStructure(AssFile const *document) const {
		if (!document || document != subtitle_source)
			return false;
		std::size_t index = 0;
		for (auto const& line : document->Events) {
			if (index >= subtitle_rows.size() || subtitle_rows[index].source != &line || subtitle_rows[index].source_id != line.Id)
				return false;
			++index;
		}
		return index == subtitle_rows.size();
	}
	void CopySubtitleRow(std::size_t index) {
		auto const& row = subtitle_rows[index];
		auto const id = row.mirror->Id;
		static_cast<AssDialogueBase&>(*row.mirror) = static_cast<AssDialogueBase const&>(*row.source);
		row.mirror->Id = id;
		row.mirror->Row = static_cast<int>(index);
	}

	void UpdateSubtitles(AssFile const *document, AssFileCommitDetails const& details, VideoSubtitleUpdateOptions options) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		auto changed = details.changed_lines;
		AssDialogue const *single[] = {details.single_line};
		if (changed.empty() && details.single_line)
			changed = single;
		bool const incremental = document && document == subtitle_source && video_subtitle_update_policy::SelectUpdateMode(details.type, changed) == video_subtitle_update_policy::UpdateMode::IncrementalLines && std::ranges::all_of(changed, [this](auto *line) { return MatchesSubtitleRow(line); });
		if (visual_interaction_id) {
			deferred_full_subtitle_sync |= !incremental;
			if (!incremental) {
				ReplaceSubtitleMirror(document);
				visual_preview_rows.clear();
				deferred_subtitle_rows.clear();
			}
			else {
				deferred_subtitle_rows.reserve(deferred_subtitle_rows.size() + changed.size());
				for (auto const *line : changed) {
					auto const index = static_cast<std::size_t>(line->Row);
					auto baseline = std::ranges::lower_bound(visual_preview_rows, line->Row, {}, &AssDialogueBase::Row);
					auto const draft = subtitle_rows[index].mirror->Text;
					CopySubtitleRow(index);
					if (baseline != visual_preview_rows.end() && baseline->Row == line->Row) {
						*baseline = static_cast<AssDialogueBase const&>(*subtitle_rows[index].mirror);
						subtitle_rows[index].mirror->Text = draft;
					}
					deferred_subtitle_rows.push_back(index);
				}
			}
			return;
		}
		if (!incremental) {
			ReplaceSubtitleMirror(document);
			ApplySubtitles({}, true, std::move(options));
		}
		else {
			std::vector<AssDialogue const *> mirrored;
			mirrored.reserve(changed.size());
			for (auto const *line : changed) {
				auto const index = static_cast<std::size_t>(line->Row);
				CopySubtitleRow(index);
				mirrored.push_back(subtitle_rows[index].mirror);
			}
			ApplySubtitles(mirrored, false, std::move(options));
		}
		FinishSubtitleUpdate();
	}

	bool BeginVisualPreview(AssFile const *document, std::uint64_t interaction_id) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		if (visual_interaction_id || subtitle_sync_required || !interaction_id || !document || document != subtitle_source || !provider || !renderer_installed || snapshot.subtitles_pending)
			return false;
		visual_interaction_id = interaction_id;
		visual_preview_rows.clear();
		deferred_subtitle_rows.clear();
		deferred_full_subtitle_sync = false;
		return true;
	}

	bool UpdateVisualPreview(std::span<VisualTextEdit const> cumulative_edits, VideoSubtitleUpdateOptions options) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		if (!visual_interaction_id || options.visual_interaction_id != visual_interaction_id || deferred_full_subtitle_sync)
			return false;
		std::vector<std::pair<std::size_t, boost::flyweight<std::string>>> prepared;
		prepared.reserve(cumulative_edits.size());
		for (auto const& edit : cumulative_edits) {
			if (edit.row < 0 || static_cast<std::size_t>(edit.row) >= subtitle_rows.size())
				return false;
			auto const& row = subtitle_rows[static_cast<std::size_t>(edit.row)];
			auto baseline = std::ranges::lower_bound(visual_preview_rows, edit.row, {}, &AssDialogueBase::Row);
			auto const& committed = baseline != visual_preview_rows.end() && baseline->Row == edit.row ? *baseline : static_cast<AssDialogueBase const&>(*row.mirror);
			if (row.source_id != edit.id || committed.Text.get() != edit.original_text)
				return false;
			prepared.emplace_back(static_cast<std::size_t>(edit.row), edit.text);
		}
		std::ranges::sort(prepared, {}, [](auto const& edit) { return edit.first; });
		if (std::ranges::adjacent_find(prepared, [](auto const& left, auto const& right) { return left.first == right.first; }) != prepared.end())
			throw std::invalid_argument("A visual preview cannot target the same subtitle row twice");
		std::vector<AssDialogueBase> next_baselines;
		next_baselines.reserve(prepared.size());
		for (auto const& [index, text] : prepared) {
			auto baseline = std::ranges::lower_bound(visual_preview_rows, static_cast<int>(index), {}, &AssDialogueBase::Row);
			next_baselines.push_back(baseline != visual_preview_rows.end() && std::cmp_equal(baseline->Row, index) ? *baseline : static_cast<AssDialogueBase const&>(*subtitle_rows[index].mirror));
		}
		std::vector<AssDialogue const *> changed;
		changed.reserve(visual_preview_rows.size() + prepared.size());
		auto next = prepared.begin();
		for (auto const& baseline : visual_preview_rows) {
			auto const index = static_cast<std::size_t>(baseline.Row);
			while (next != prepared.end() && next->first < index)
				++next;
			if (next != prepared.end() && next->first == index)
				continue;
			auto *line = subtitle_rows[index].mirror;
			if (line->Text != baseline.Text) {
				static_cast<AssDialogueBase&>(*line) = baseline;
				changed.push_back(line);
			}
		}
		for (auto const& [index, text] : prepared) {
			auto *line = subtitle_rows[index].mirror;
			if (line->Text != text) {
				line->Text = text;
				changed.push_back(line);
			}
		}
		visual_preview_rows = std::move(next_baselines);
		std::ranges::sort(changed, {}, [](auto const *line) { return line->Row; });
		auto const duplicates = std::ranges::unique(changed);
		changed.erase(duplicates.begin(), duplicates.end());
		ApplySubtitles(changed, false, std::move(options));
		return true;
	}

	void RetireVisualPreview(bool publish) {
		if (!visual_interaction_id)
			return;
		std::vector<AssDialogue const *> changed;
		changed.reserve(visual_preview_rows.size() + deferred_subtitle_rows.size());
		for (auto const& baseline : visual_preview_rows) {
			auto *line = subtitle_rows[static_cast<std::size_t>(baseline.Row)].mirror;
			static_cast<AssDialogueBase&>(*line) = baseline;
			changed.push_back(line);
		}
		for (auto index : deferred_subtitle_rows)
			changed.push_back(subtitle_rows[index].mirror);
		std::ranges::sort(changed, {}, [](auto const *line) { return line->Row; });
		auto const duplicates = std::ranges::unique(changed);
		changed.erase(duplicates.begin(), duplicates.end());
		bool const full = deferred_full_subtitle_sync;
		visual_interaction_id = 0;
		visual_preview_rows.clear();
		deferred_subtitle_rows.clear();
		deferred_full_subtitle_sync = false;
		latest_subtitle_options = {};
		if (publish)
			ApplySubtitles(changed, full);
	}
	void CancelVisualPreview() {
		if (provider)
			provider->CancelPendingFrameRequests();
		RetireVisualPreview(false);
		latest_subtitle_options = {};
		subtitle_sync_required = provider && subtitles;
		snapshot.frame_pending = false;
		snapshot.playback_request_pending = false;
		snapshot.desired_playback_frame = -1;
	}
	void EndVisualPreview(AssFile const *document, VideoSubtitleUpdateOptions options) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		if (!visual_interaction_id)
			return;
		if (options.visual_interaction_id != visual_interaction_id)
			throw std::invalid_argument("A visual preview must end with its own interaction identity");
		bool const full = deferred_full_subtitle_sync || !MatchesSubtitleStructure(document);
		std::vector<AssDialogue const *> changed;
		if (full)
			ReplaceSubtitleMirror(document);
		else {
			deferred_subtitle_rows.reserve(deferred_subtitle_rows.size() + visual_preview_rows.size());
			for (auto const& baseline : visual_preview_rows)
				deferred_subtitle_rows.push_back(static_cast<std::size_t>(baseline.Row));
			std::ranges::sort(deferred_subtitle_rows);
			auto const duplicates = std::ranges::unique(deferred_subtitle_rows);
			deferred_subtitle_rows.erase(duplicates.begin(), duplicates.end());
			changed.reserve(deferred_subtitle_rows.size());
			for (auto index : deferred_subtitle_rows) {
				CopySubtitleRow(index);
				changed.push_back(subtitle_rows[index].mirror);
			}
		}
		visual_interaction_id = 0;
		visual_preview_rows.clear();
		deferred_subtitle_rows.clear();
		deferred_full_subtitle_sync = false;
		ApplySubtitles(changed, full, std::move(options));
		FinishSubtitleUpdate();
	}
	void ObserveDelivery(VideoSessionDeliveryStage stage, std::uint64_t generation, int frame,
						 double time, VideoRenderDeliveryVersion version) const {
		if (delivery_observer)
			delivery_observer({.stage = stage,
							   .timestamp = std::chrono::steady_clock::now(),
							   .source_generation = generation,
							   .current_source_generation = snapshot.source_generation,
							   .frame_revision = snapshot.frame_revision,
							   .frame_number = frame,
							   .requested_frame = snapshot.requested_frame,
							   .time_ms = time,
							   .version = version,
							   .frame_pending = snapshot.frame_pending,
							   .playback_request_pending = snapshot.playback_request_pending});
	}

	AsyncVideoProviderEventSink EventSink(std::uint64_t generation) {
		auto weak = weak_from_this();
		AsyncVideoProviderEventSink sink;
		sink.on_frame_ready = [weak, generation](VideoRenderPacket packet, double time) {
			auto owner = weak.lock();
			if (!owner || owner->shut_down || owner->subtitle_sync_required || owner->snapshot.subtitles_pending || owner->accepted_generation != generation || !owner->provider || !owner->provider->IsCurrent(packet, owner->snapshot.requested_frame)) {
				if (owner)
					owner->ObserveDelivery(VideoSessionDeliveryStage::RejectedBeforeUpload, generation, packet.frame_number, time, packet.delivery_version);
				return;
			}
			auto frame = packet.frame_number;
			auto version = packet.delivery_version;
			if (owner->callbacks.on_frame_ready)
				owner->callbacks.on_frame_ready(std::move(packet), time);
			if (owner->shut_down || owner->subtitle_sync_required || owner->snapshot.subtitles_pending || owner->accepted_generation != generation || !owner->provider || owner->snapshot.requested_frame != frame || !owner->provider->IsCurrent(version)) {
				owner->ObserveDelivery(VideoSessionDeliveryStage::RejectedAfterUpload, generation, frame, time, version);
				return;
			}
			owner->snapshot.displayed_frame = frame;
			owner->snapshot.accepted_frame_version = version;
			owner->snapshot.frame_revision = ++owner->next_frame_revision;
			owner->snapshot.frame_pending = false;
			owner->snapshot.playback_request_pending = false;
			owner->snapshot.last_frame_error.clear();
			owner->ObserveDelivery(VideoSessionDeliveryStage::Accepted, generation, frame, time, version);
			owner->Notify();
			if (owner->QueuePlaybackFrame())
				owner->Notify();
		};
		sink.on_video_error = [weak, generation](std::string const& error) {
			if (auto owner = weak.lock(); owner && !owner->shut_down && !owner->subtitle_sync_required && owner->accepted_generation == generation) {
				owner->CancelPlaybackFrames();
				owner->snapshot.frame_pending = false;
				owner->snapshot.last_frame_error = error;
				if (owner->callbacks.on_error)
					owner->callbacks.on_error(error);
				owner->Notify();
			}
		};
		sink.on_subtitles_error = sink.on_video_error;
		sink.on_video_error_versioned = [weak, generation, callback = sink.on_video_error](std::string const& error, VideoRenderDeliveryVersion version) {
			auto owner = weak.lock();
			if (!owner || owner->shut_down || owner->accepted_generation != generation || !owner->provider || !owner->provider->IsCurrent(version))
				return;
			callback(error);
		};
		sink.on_subtitles_error_versioned = sink.on_video_error_versioned;
		return CreateAsyncVideoProviderMainThreadSink(lifetime, std::move(sink));
	}

	void RunOpen(std::shared_ptr<OpenOperation> const& operation) {
		auto completed = std::make_shared<CompletedOpen>();
		auto stop = operation->cancellation.get_token();
		OpenProgressRunner runner(stop, [this, operation](VideoOpenProgress progress) { PublishProgress(operation, std::move(progress)); });
		auto choice = std::make_shared<OpenChoiceSink>(stop, lifetime, callbacks.on_choice);
		ClearLastVideoProviderSelectionReport();
		try {
			completed->opened = video_session_ops::OpenVideoProvider(operation->request, [&] {
				auto source = source_factory(operation->request, &runner, choice);
				if (stop.stop_requested())
					throw agi::UserCancelException(_("Video opening cancelled"));
				if (!source)
					throw VideoOpenError(_("Video provider factory returned null"));
				return std::make_unique<AsyncVideoProvider>(std::move(source), nullptr, EventSink(operation->generation)); }, GetLastVideoProviderSelectionReport);
			if (completed->opened.provider) {
				auto const& opened_provider = *completed->opened.provider;
				completed->width = opened_provider.GetWidth();
				completed->height = opened_provider.GetHeight();
				completed->frame_count = opened_provider.GetFrameCount();
				if (completed->width <= 0 || completed->height <= 0 || completed->frame_count <= 0)
					throw VideoOpenError(_("Video provider returned invalid dimensions or an empty video"));
				completed->summary = video_session_ops::BuildOpenedVideoSummary(opened_provider, operation->request.path,
																				[](agi::fs::path const& path) { return MatroskaWrapper::GetSubtitleAvailability(path).text; });
				if (!completed->summary.timecodes.IsLoaded())
					throw VideoOpenError(_("Video provider returned no frame timing information"));
				completed->plan = video_session_ops::PlanPostOpen(completed->summary, false, {}, operation->request.path);
#ifdef WITH_SCENECHANGE
				completed->scenechange_available = opened_provider.PrepareSceneChangeKeyframes().has_value();
#endif
				completed->source_choices = choice->TakeSourceChoices();
			}
		}
		catch (agi::Exception const& error) {
			completed->opened.result = media_open::Failed(media_open::MediaKind::Video, media_open::OpenStatus::Error, error.GetMessage(), GetLastVideoProviderSelectionReport());
		}
		catch (std::exception const& error) {
			completed->opened.result = media_open::Failed(media_open::MediaKind::Video, media_open::OpenStatus::Error, error.what(), GetLastVideoProviderSelectionReport());
		}
		catch (...) {
			completed->opened.result = media_open::Failed(media_open::MediaKind::Video, media_open::OpenStatus::Error, _("Unknown video opening error"), GetLastVideoProviderSelectionReport());
		}
		if (stop.stop_requested() || !completed->opened.result.opened) {
			completed->opened.provider.reset();
			if (stop.stop_requested())
				return;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation, completed] {
			if (auto owner = weak.lock(); owner && owner->current_open == operation && !operation->cancellation.stop_requested())
				owner->AcceptOpen(operation, *completed);
		});
	}

	void RetireProvider() {
		ResetMotion();
		CancelKeyPointRange();
		if (current_scenechange)
			current_scenechange->Cancel();
		current_scenechange.reset();
		snapshot.scenechange_pending = false;
		snapshot.scenechange_available = false;
		AdvanceKeyframeRevision();
		accepted_generation = 0;
		snapshot.source_generation = 0;
		snapshot.frame_pending = false;
		snapshot.playback_request_pending = false;
		snapshot.desired_playback_frame = -1;
		snapshot.last_frame_error.clear();
		snapshot.accepted_frame_version.reset();
		snapshot.submitted_frame_version.reset();
		if (current_renderer)
			current_renderer->cancellation.request_stop();
		current_renderer.reset();
		renderer_installed = false;
		renderer_fonts.reset();
		renderer_stream.reset();
		bitmap_renderer_may_be_installed = false;
		renderer_preference.clear();
		renderer_requires_preference = false;
		snapshot.subtitles_pending = false;
		snapshot.subtitles_ready = false;
		snapshot.subtitles_error.clear();
		snapshot.subtitles_provider.clear();
		if (!provider)
			return;
		provider->CancelPendingFrameRequests();
		{
			std::scoped_lock lock(work_mutex);
			retired_providers.push_back(std::move(provider));
		}
		work_changed.notify_one();
	}

	void AcceptOpen(std::shared_ptr<OpenOperation> const& operation, CompletedOpen& completed) {
		if (completed.opened.provider) {
			if (callbacks.on_timecodes_changing)
				callbacks.on_timecodes_changing();
			if (shut_down || current_open != operation || operation->cancellation.stop_requested())
				return;
		}
		current_open.reset();
		snapshot.opening = false;
		snapshot.opening_path.clear();
		snapshot.progress = {};
		snapshot.last_open = std::move(completed.opened.result);
		if (!completed.opened.provider) {
			Notify();
			return;
		}
		RetireProvider();
		provider = std::move(completed.opened.provider);
		snapshot.source_choices = std::move(completed.source_choices);
		accepted_generation = operation->generation;
		snapshot.source_generation = accepted_generation;
		snapshot.loaded = true;
		snapshot.scenechange_available = completed.scenechange_available;
		snapshot.scenechange_progress = {};
		snapshot.scenechange_error.clear();
		snapshot.scenechange_outcome = SceneChangeOutcome::NotStarted;
		snapshot.path = operation->request.path;
		snapshot.width = completed.width;
		snapshot.height = completed.height;
		snapshot.frame_count = completed.frame_count;
		snapshot.selected_provider = snapshot.last_open.selected_provider;
		snapshot.decoder_name = snapshot.last_open.decoder_name;
		provider_timecodes = completed.summary.timecodes;
		provider_keyframes = completed.summary.keyframes;
		snapshot.summary = std::move(completed.summary);
		snapshot.timecodes_file.clear();
		snapshot.keyframes_file.clear();
		++snapshot.timing_revision;
		provider->SetSubtitlesTimecodes(snapshot.summary.timecodes);
		snapshot.summary.display_aspect_ratio_override = completed.plan.display_aspect_ratio_override;
		snapshot.displayed_frame = -1;
		PrepareRenderer();
		ApplySubtitles();
		Seek(completed.plan.initial_frame);
	}

	void Open(agi::fs::path path, std::string preferred_provider) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		RetireVisualPreview(true);
		CancelKeyPointRange();
		if (current_open)
			current_open->cancellation.request_stop();
		if (current_scenechange)
			current_scenechange->Cancel();
		auto operation = std::make_shared<OpenOperation>();
		operation->request.path = std::move(path);
		operation->request.preferred_provider = std::move(preferred_provider);
		operation->generation = ++next_generation;
		current_open = operation;
		++snapshot.open_revision;
		snapshot.opening = true;
		snapshot.opening_path = operation->request.path;
		snapshot.progress = {};
		snapshot.last_open = {};
		{
			std::scoped_lock lock(work_mutex);
			pending_open = operation;
		}
		work_changed.notify_one();
		Notify();
	}

	void ApplyTimecodes(agi::vfr::Framerate const& timecodes, agi::fs::path path) {
		if (current_keypoint)
			throw std::logic_error("Cannot change timecodes while a KeyPoint scan is pending");
		if (callbacks.on_timecodes_changing)
			callbacks.on_timecodes_changing();
		if (shut_down)
			return;
		ResetMotion();
		if (provider) {
			provider->CancelPendingFrameRequests();
			provider->SetSubtitlesTimecodes(timecodes);
		}
		snapshot.summary.timecodes = timecodes;
		snapshot.timecodes_file = std::move(path);
		++snapshot.timing_revision;
		snapshot.desired_playback_frame = -1;
		snapshot.playback_request_pending = false;
		snapshot.frame_pending = false;
		snapshot.accepted_frame_version.reset();
		snapshot.submitted_frame_version.reset();
		if (provider) {
			auto frame = snapshot.displayed_frame >= 0 ? snapshot.displayed_frame : snapshot.requested_frame;
			frame = std::clamp(frame, 0, snapshot.frame_count - 1);
			provider->SetCurrentFrameContext(frame, snapshot.summary.timecodes.TimeAtFrame(frame));
			RequestFrame(frame);
		}
		Notify();
	}

	void LoadTimecodes(agi::fs::path path) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		if (current_keypoint)
			throw std::logic_error("Cannot change timecodes while a KeyPoint scan is pending");
		auto timecodes = agi::vfr::Framerate(path);
		ApplyTimecodes(timecodes, std::move(path));
	}

	void CloseTimecodes() {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		ApplyTimecodes(provider_timecodes, {});
	}

	void LoadKeyframes(agi::fs::path path) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		if (current_keypoint)
			throw std::logic_error("Cannot change keyframes while a KeyPoint scan is pending");
		auto keyframes = agi::keyframe::Load(path);
		ResetMotion();
		if (current_scenechange)
			current_scenechange->Cancel();
		AdvanceKeyframeRevision();
		snapshot.summary.keyframes = std::move(keyframes);
		snapshot.keyframes_file = std::move(path);
		++snapshot.timing_revision;
		Notify();
	}

	void CloseKeyframes() {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		if (current_keypoint)
			throw std::logic_error("Cannot change keyframes while a KeyPoint scan is pending");
		ResetMotion();
		if (current_scenechange)
			current_scenechange->Cancel();
		AdvanceKeyframeRevision();
		snapshot.summary.keyframes = provider_keyframes;
		snapshot.keyframes_file.clear();
		++snapshot.timing_revision;
		Notify();
	}

	void RequestFrame(int frame) {
		if (!provider || shut_down)
			return;
		if (subtitle_sync_required)
			ApplySubtitles();
		snapshot.requested_frame = std::clamp(frame, 0, snapshot.frame_count - 1);
		snapshot.frame_pending = true;
		snapshot.last_frame_error.clear();
		// Match VideoController: AsyncVideoProvider's packet/subtitle timeline
		// uses milliseconds, despite the legacy RequestFrame header comment.
		auto time = snapshot.summary.timecodes.TimeAtFrame(snapshot.requested_frame);
		snapshot.submitted_frame_version = provider->RequestFrame(snapshot.requested_frame, time, true);
		ObserveDelivery(VideoSessionDeliveryStage::Requested, accepted_generation, snapshot.requested_frame, time, *snapshot.submitted_frame_version);
	}

	void Seek(int frame) {
		if (!provider || shut_down)
			return;
		snapshot.desired_playback_frame = -1;
		snapshot.playback_request_pending = false;
		RequestFrame(frame);
		Notify();
	}

	std::optional<SourceFrameGeometry> FrameGeometry() const {
		if (!provider || shut_down || current_keypoint)
			return std::nullopt;
		return provider->GetFrameGeometry();
	}

	// The time comes from the session's own timecodes so the frame and time
	// handed to the provider cannot disagree with what is on screen.
	std::shared_ptr<VideoFrame> RawFrame(int frame) {
		if (!provider || shut_down || snapshot.scenechange_pending || current_keypoint || current_motion || frame < 0)
			return nullptr;
		return provider->GetFrameBgra(frame, snapshot.summary.timecodes.TimeAtFrame(frame), true);
	}

	bool QueuePlaybackFrame() {
		if (!provider || shut_down || snapshot.subtitles_pending || snapshot.desired_playback_frame < 0 || snapshot.playback_request_pending)
			return false;
		if (subtitle_sync_required)
			ApplySubtitles();
		if (!snapshot.frame_pending && snapshot.displayed_frame == snapshot.desired_playback_frame && snapshot.accepted_frame_version && provider->IsCurrent(*snapshot.accepted_frame_version)) {
			ObserveDelivery(VideoSessionDeliveryStage::ReusedAccepted, accepted_generation, snapshot.displayed_frame,
							snapshot.summary.timecodes.TimeAtFrame(snapshot.displayed_frame), *snapshot.accepted_frame_version);
			return false;
		}
		snapshot.playback_request_pending = true;
		RequestFrame(snapshot.desired_playback_frame);
		return true;
	}

	void RequestPlaybackFrame(int frame) {
		if (!provider || shut_down || current_motion)
			return;
		auto target = std::clamp(frame, 0, snapshot.frame_count - 1);
		bool changed = snapshot.desired_playback_frame != target;
		snapshot.desired_playback_frame = target;
		if (QueuePlaybackFrame() || changed)
			Notify();
	}

	void CancelPlaybackFrames() {
		if (snapshot.desired_playback_frame < 0)
			return;
		snapshot.submitted_frame_version.reset();
		if (provider) {
			provider->CancelPendingFrameRequests();
			if (snapshot.displayed_frame >= 0) {
				snapshot.requested_frame = snapshot.displayed_frame;
				provider->SetCurrentFrameContext(snapshot.displayed_frame, snapshot.summary.timecodes.TimeAtFrame(snapshot.displayed_frame));
			}
		}
		snapshot.desired_playback_frame = -1;
		snapshot.playback_request_pending = false;
		snapshot.frame_pending = false;
	}

	void CancelOpen() {
		if (!current_open)
			return;
		current_open->cancellation.request_stop();
		current_open.reset();
		snapshot.opening = false;
		snapshot.opening_path.clear();
		snapshot.progress = {};
		snapshot.last_open = media_open::Failed(media_open::MediaKind::Video, media_open::OpenStatus::Cancelled, {});
		Notify();
	}

	void Close() {
		RetireVisualPreview(false);
		if (current_open)
			current_open->cancellation.request_stop();
		current_open.reset();
		RetireProvider();
		auto timecodes = snapshot.summary.timecodes;
		auto keyframes = std::move(snapshot.summary.keyframes);
		auto timecodes_file = std::move(snapshot.timecodes_file);
		auto keyframes_file = std::move(snapshot.keyframes_file);
		auto timing_revision = snapshot.timing_revision;
		auto const open_revision = snapshot.open_revision + 1;
		snapshot = {};
		snapshot.open_revision = open_revision;
		snapshot.keypoint_pending = current_keypoint != nullptr;
		snapshot.motion_track_pending = current_motion != nullptr;
		if (current_motion) {
			snapshot.motion_track_job_id = current_motion->id;
			snapshot.motion_track_progress = {.title = _("Motion Track"), .message = _("Waiting for tracking to finish")};
		}
		if (current_keypoint)
			snapshot.keypoint_progress = {.title = _("Scanning KeyPoint range"), .message = _("Waiting for video scan to finish")};
		snapshot.summary.timecodes = timecodes;
		snapshot.summary.keyframes = std::move(keyframes);
		snapshot.timecodes_file = std::move(timecodes_file);
		snapshot.keyframes_file = std::move(keyframes_file);
		snapshot.timing_revision = timing_revision;
		snapshot.keyframe_revision = keyframe_revision;
		provider_timecodes = {};
		provider_keyframes.clear();
		Notify();
	}

	void Shutdown() {
		if (shut_down)
			return;
		shut_down = true;
		subtitle_provider_connection.Disconnect();
		secondary_subtitle_provider_connection.Disconnect();
		Close();
		// Keep the lifetime object itself stable until the worker is joined.
		// UI callbacks also check shut_down/current_open/accepted_generation.
		worker.request_stop();
		work_changed.notify_one();
		if (worker.joinable())
			worker.join();
		if (auto operation = current_keypoint)
			CompleteKeyPoint(operation, {}, {});
		if (auto operation = current_motion)
			CompleteMotion(operation);
		snapshot = {};
		lifetime.reset();
	}
};

VideoSession::VideoSession(VideoSessionCallbacks callbacks, VideoSessionSourceFactory source_factory, VideoSessionSubtitleProviderPolicy subtitle_provider_policy)
	: impl(std::make_shared<Impl>(std::move(callbacks), std::move(source_factory), subtitle_provider_policy)) {
	agi::ui::VerifyAccess();
	impl->StartWorker();
}

VideoSession::~VideoSession() { Shutdown(); }

void VideoSession::Open(agi::fs::path path, std::string preferred_provider) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Open(std::move(path), std::move(preferred_provider));
}

void VideoSession::LoadTimecodes(agi::fs::path path) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->LoadTimecodes(std::move(path));
}

void VideoSession::SaveTimecodes(agi::fs::path const& path) const {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->snapshot.summary.timecodes.Save(path, owner->provider ? owner->provider->GetFrameCount() : -1);
}

void VideoSession::CloseTimecodes() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CloseTimecodes();
}

void VideoSession::LoadKeyframes(agi::fs::path path) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->LoadKeyframes(std::move(path));
}

void VideoSession::SaveKeyframes(agi::fs::path const& path) const {
	agi::ui::VerifyAccess();
	auto owner = impl;
	agi::keyframe::Save(path, owner->snapshot.summary.keyframes);
}

void VideoSession::CloseKeyframes() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CloseKeyframes();
}

void VideoSession::GenerateSceneChangeKeyframes(bool reuse_cache) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->GenerateSceneChangeKeyframes(reuse_cache);
}

void VideoSession::CancelSceneChangeKeyframes() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelSceneChangeKeyframes();
}

bool VideoSession::FindKeyPointRange(KeyPointRangeScanRequest request, VideoKeyPointScanCallback callback) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->FindKeyPointRange(request, std::move(callback));
}

void VideoSession::CancelKeyPointRange() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelKeyPointRange();
}

std::optional<std::uint64_t> VideoSession::AnalyzeMotionTrack(VideoMotionTrackRequest request, VideoMotionTrackCallback callback) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->AnalyzeMotion(request, std::move(callback));
}

bool VideoSession::CanAnalyzeMotionTrack() const {
	agi::ui::VerifyAccess();
	auto const& owner = *impl;
	return !owner.shut_down && owner.provider && !owner.snapshot.opening && !owner.current_motion &&
		   !owner.current_keypoint && !owner.current_scenechange;
}

void VideoSession::CancelMotionTrack(std::uint64_t job_id) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelMotion(job_id);
	owner->Notify();
}

void VideoSession::ResetMotionTrack() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->ResetMotion();
	owner->Notify();
}

void VideoSession::Seek(int frame) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Seek(frame);
}

void VideoSession::RequestPlaybackFrame(int frame) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->RequestPlaybackFrame(frame);
}

void VideoSession::CancelPlaybackFrames() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelPlaybackFrames();
	owner->Notify();
}

void VideoSession::SetSubtitles(AssFile const *subtitles) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->SetSubtitles(subtitles);
}

void VideoSession::UpdateSubtitles(AssFile const *document, AssFileCommitDetails const& details, VideoSubtitleUpdateOptions options) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->UpdateSubtitles(document, details, std::move(options));
}

bool VideoSession::BeginVisualPreview(AssFile const *document, std::uint64_t interaction_id) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->BeginVisualPreview(document, interaction_id);
}

bool VideoSession::UpdateVisualPreview(std::span<VisualTextEdit const> edits, VideoSubtitleUpdateOptions options) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->UpdateVisualPreview(edits, std::move(options));
}

void VideoSession::EndVisualPreview(AssFile const *document, VideoSubtitleUpdateOptions options) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->EndVisualPreview(document, std::move(options));
}

void VideoSession::SetBitmapSubtitles(std::shared_ptr<const SecondarySubtitlePacketStream> stream) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->SetBitmapSubtitles(std::move(stream));
}

void VideoSession::CancelVisualPreview() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelVisualPreview();
}

void VideoSession::CancelOpen() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelOpen();
}

void VideoSession::Close() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Close();
}

void VideoSession::Shutdown() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Shutdown();
}

void VideoSession::SetDeliveryObserver(std::function<void(VideoSessionDeliveryEvent const&)> observer) {
	agi::ui::VerifyAccess();
	impl->delivery_observer = std::move(observer);
}

VideoSessionSnapshot const& VideoSession::Snapshot() const {
	agi::ui::VerifyAccess();
	return impl->snapshot;
}

std::optional<VideoSessionDetails> VideoSession::Details() const {
	agi::ui::VerifyAccess();
	auto owner = impl;
	if (!owner->provider || owner->shut_down || owner->snapshot.opening || owner->current_keypoint)
		return std::nullopt;
	auto const& provider = *owner->provider;
	return VideoSessionDetails{.fps = provider.GetFPS(),
							   .output_mode = provider.GetSelectedSourceMode(),
							   .native_format = provider.GetNativeFormatDescription(),
							   .render_color = provider.GetColorMetadata(),
							   .source_color = provider.GetRealColorMetadata(),
							   .render_matrix = provider.GetColorSpace(),
							   .source_matrix = provider.GetRealColorSpace(),
							   .warning = provider.GetWarning()};
}

std::optional<VideoPropertyUpdateInput> VideoSession::PropertyUpdateInput(AssFile const *file, VideoResolutionMismatchMode mode) const {
	agi::ui::VerifyAccess();
	if (!file || !impl->provider || impl->shut_down || impl->snapshot.opening)
		return std::nullopt;
	return BuildVideoPropertyUpdateInput(file, impl->provider.get(), mode);
}

std::optional<SourceFrameGeometry> VideoSession::FrameGeometry() const {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->FrameGeometry();
}

std::shared_ptr<VideoFrame> VideoSession::RawFrame(int frame) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->RawFrame(frame);
}
}
