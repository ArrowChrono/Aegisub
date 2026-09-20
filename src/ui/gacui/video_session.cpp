#include "video_session.h"

#include "async_video_provider.h"
#include "include/aegisub/subtitles_provider.h"
#include "include/aegisub/video_provider.h"
#include "ui_dispatch.h"
#include "video_provider_manager.h"
#include "video_session_ops.h"

#include <libaegisub/background_runner.h>
#include <libaegisub/exception.h>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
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
			throw agi::UserCancelException("Video opening cancelled");
		task(this);
		if (IsCancelled())
			throw agi::UserCancelException("Video opening cancelled");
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
		return stop.stop_requested() ? std::nullopt : reply->choice;
	}
};

}

struct VideoSession::Impl : std::enable_shared_from_this<Impl> {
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
		int width = 0;
		int height = 0;
		int frame_count = 0;
	};

	VideoSessionCallbacks callbacks;
	VideoSessionSourceFactory source_factory;
	VideoSessionSnapshot snapshot;
	agi::ui::Lifetime lifetime = agi::ui::MakeLifetime();
	std::unique_ptr<AsyncVideoProvider> provider;
	std::shared_ptr<OpenOperation> current_open;
	std::uint64_t next_generation = 0;
	std::uint64_t accepted_generation = 0;
	bool shut_down = false;

	std::mutex work_mutex;
	std::condition_variable_any work_changed;
	std::shared_ptr<OpenOperation> pending_open;
	std::vector<std::unique_ptr<AsyncVideoProvider>> retired_providers;
	std::jthread worker;

	Impl(VideoSessionCallbacks callbacks, VideoSessionSourceFactory source_factory)
		: callbacks(std::move(callbacks)), source_factory(std::move(source_factory)) {
		if (!this->source_factory) {
			this->source_factory = [](media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner,
									  std::shared_ptr<agi::SingleChoiceInteractionSink> choices) {
				return VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix,
																	  request.preferred_provider.value_or(""), runner, std::move(choices));
			};
		}
	}

	void StartWorker() {
		worker = std::jthread([this](std::stop_token const& stop) {
			for (;;) {
				std::shared_ptr<OpenOperation> operation;
				std::vector<std::unique_ptr<AsyncVideoProvider>> retiring;
				{
					std::unique_lock lock(work_mutex);
					work_changed.wait(lock, stop, [&] { return pending_open || !retired_providers.empty(); });
					retiring.swap(retired_providers);
					operation = std::move(pending_open);
				}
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

	void Notify() {
		if (!shut_down && callbacks.on_state_changed)
			callbacks.on_state_changed(snapshot);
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

	AsyncVideoProviderEventSink EventSink(std::uint64_t generation) {
		auto weak = weak_from_this();
		AsyncVideoProviderEventSink sink;
		sink.on_frame_ready = [weak, generation](VideoRenderPacket packet, double time) {
			auto owner = weak.lock();
			if (!owner || owner->shut_down || owner->accepted_generation != generation || !owner->provider || !owner->provider->IsCurrent(packet, owner->snapshot.requested_frame))
				return;
			auto frame = packet.frame_number;
			auto version = packet.delivery_version;
			if (owner->callbacks.on_frame_ready)
				owner->callbacks.on_frame_ready(std::move(packet), time);
			if (owner->shut_down || owner->accepted_generation != generation || !owner->provider || owner->snapshot.requested_frame != frame || !owner->provider->IsCurrent(version))
				return;
			owner->snapshot.displayed_frame = frame;
			owner->Notify();
		};
		sink.on_video_error = [weak, generation](std::string const& error) {
			if (auto owner = weak.lock(); owner && !owner->shut_down && owner->accepted_generation == generation && owner->callbacks.on_error)
				owner->callbacks.on_error(error);
		};
		sink.on_subtitles_error = sink.on_video_error;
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
					throw agi::UserCancelException("Video opening cancelled");
				if (!source)
					throw VideoOpenError("Video provider factory returned null");
				return std::make_unique<AsyncVideoProvider>(std::move(source), nullptr, EventSink(operation->generation)); }, GetLastVideoProviderSelectionReport);
			if (completed->opened.provider) {
				auto const& opened_provider = *completed->opened.provider;
				completed->width = opened_provider.GetWidth();
				completed->height = opened_provider.GetHeight();
				completed->frame_count = opened_provider.GetFrameCount();
				if (completed->width <= 0 || completed->height <= 0 || completed->frame_count <= 0)
					throw VideoOpenError("Video provider returned invalid dimensions or an empty video");
				completed->summary = video_session_ops::BuildOpenedVideoSummary(opened_provider, operation->request.path);
				if (!completed->summary.timecodes.IsLoaded())
					throw VideoOpenError("Video provider returned no frame timing information");
				completed->plan = video_session_ops::PlanPostOpen(completed->summary, false, {}, operation->request.path);
			}
		}
		catch (agi::Exception const& error) {
			completed->opened.result = media_open::Failed(media_open::MediaKind::Video, media_open::OpenStatus::Error, error.GetMessage(), GetLastVideoProviderSelectionReport());
		}
		catch (std::exception const& error) {
			completed->opened.result = media_open::Failed(media_open::MediaKind::Video, media_open::OpenStatus::Error, error.what(), GetLastVideoProviderSelectionReport());
		}
		catch (...) {
			completed->opened.result = media_open::Failed(media_open::MediaKind::Video, media_open::OpenStatus::Error, "Unknown video opening error", GetLastVideoProviderSelectionReport());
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
		accepted_generation = 0;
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
		accepted_generation = operation->generation;
		snapshot.loaded = true;
		snapshot.path = operation->request.path;
		snapshot.width = completed.width;
		snapshot.height = completed.height;
		snapshot.frame_count = completed.frame_count;
		snapshot.selected_provider = snapshot.last_open.selected_provider;
		snapshot.decoder_name = snapshot.last_open.decoder_name;
		snapshot.summary = std::move(completed.summary);
		snapshot.summary.display_aspect_ratio_override = completed.plan.display_aspect_ratio_override;
		snapshot.displayed_frame = -1;
		Seek(completed.plan.initial_frame);
	}

	void Open(agi::fs::path path, std::string preferred_provider) {
		if (shut_down)
			throw std::logic_error("The video session has shut down");
		if (current_open)
			current_open->cancellation.request_stop();
		auto operation = std::make_shared<OpenOperation>();
		operation->request.path = std::move(path);
		operation->request.preferred_provider = std::move(preferred_provider);
		operation->generation = ++next_generation;
		current_open = operation;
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

	void Seek(int frame) {
		if (!provider || shut_down)
			return;
		snapshot.requested_frame = std::clamp(frame, 0, snapshot.frame_count - 1);
		// Match VideoController: AsyncVideoProvider's packet/subtitle timeline
		// uses milliseconds, despite the legacy RequestFrame header comment.
		auto time = snapshot.summary.timecodes.TimeAtFrame(snapshot.requested_frame);
		provider->RequestFrame(snapshot.requested_frame, time, true);
		Notify();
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
		if (current_open)
			current_open->cancellation.request_stop();
		current_open.reset();
		RetireProvider();
		snapshot = {};
		Notify();
	}

	void Shutdown() {
		if (shut_down)
			return;
		shut_down = true;
		Close();
		// Keep the lifetime object itself stable until the worker is joined.
		// UI callbacks also check shut_down/current_open/accepted_generation.
		worker.request_stop();
		work_changed.notify_one();
		if (worker.joinable())
			worker.join();
		lifetime.reset();
	}
};

VideoSession::VideoSession(VideoSessionCallbacks callbacks, VideoSessionSourceFactory source_factory)
	: impl(std::make_shared<Impl>(std::move(callbacks), std::move(source_factory))) {
	agi::ui::VerifyAccess();
	impl->StartWorker();
}

VideoSession::~VideoSession() { Shutdown(); }

void VideoSession::Open(agi::fs::path path, std::string preferred_provider) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Open(std::move(path), std::move(preferred_provider));
}

void VideoSession::Seek(int frame) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Seek(frame);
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

VideoSessionSnapshot const& VideoSession::Snapshot() const {
	agi::ui::VerifyAccess();
	return impl->snapshot;
}

}
