#include "audio_session.h"
#include "translation_service.h"

#include "audio_display_source.h"
#include "audio_provider_factory.h"
#include "audio_waveform_column_ref.h"
#include "audio_waveform_summary_cache.h"
#include "include/aegisub/audio_player.h"
#include "options.h"
#include "project_session_ops.h"
#include "ui_dispatch.h"

#include <libaegisub/access.h>
#include <libaegisub/audio/provider.h>
#include <libaegisub/background_runner.h>
#include <libaegisub/exception.h>
#include <libaegisub/path.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <utility>

namespace aegisub::gacui {
namespace {

// The shared cache batches provider reads. Check between those reads so a
// replaced viewport or playback command cannot leave a whole block running.
// An individual native decoder call still has its provider's latency contract.
class WaveformDisplaySource final : public AudioDisplaySource {
	std::unique_ptr<AudioDisplaySource> source;
	std::stop_token cancellation;

	void CheckCancellation() const {
		if (cancellation.stop_requested())
			throw agi::UserCancelException("Waveform request cancelled");
	}

	public:
	explicit WaveformDisplaySource(agi::AudioProvider *provider)
		: source(CreateInt16MonoAudioDisplaySource(provider)) {}
	void SetCancellation(std::stop_token stop) { cancellation = std::move(stop); }
	[[nodiscard]] int64_t GetNumSamples() const override { return source->GetNumSamples(); }
	[[nodiscard]] int GetChannels() const override { return source->GetChannels(); }
	[[nodiscard]] int GetSampleRate() const override { return source->GetSampleRate(); }
	void GetFloatAudio(float *buffer, int64_t start, int64_t count) const override {
		CheckCancellation();
		source->GetFloatAudio(buffer, start, count);
		CheckCancellation();
	}
	bool GetInt16MonoAudio(int16_t *buffer, int64_t start, int64_t count) const override {
		CheckCancellation();
		bool result = source->GetInt16MonoAudio(buffer, start, count);
		CheckCancellation();
		return result;
	}
};

class AudioProgressRunner final : public agi::BackgroundRunner, public agi::ProgressSink {
	std::stop_token stop;
	AudioOpenProgress progress;
	std::function<void(AudioOpenProgress)> publish;

	public:
	AudioProgressRunner(std::stop_token stop, std::function<void(AudioOpenProgress)> publish)
		: stop(std::move(stop)), publish(std::move(publish)) {}
	void Run(std::function<void(agi::ProgressSink *)> task) override {
		if (IsCancelled())
			throw agi::UserCancelException("Audio opening cancelled");
		task(this);
		if (IsCancelled())
			throw agi::UserCancelException("Audio opening cancelled");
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

class AudioChoiceSink final : public agi::SingleChoiceInteractionSink {
	struct Reply {
		std::mutex mutex;
		std::condition_variable_any changed;
		bool answered = false;
		std::optional<int> choice;
	};
	std::stop_token stop;
	agi::ui::WeakLifetime lifetime;
	decltype(AudioSessionCallbacks::on_choice) callback;

	public:
	AudioChoiceSink(std::stop_token stop, agi::ui::WeakLifetime lifetime, decltype(callback) callback)
		: stop(std::move(stop)), lifetime(std::move(lifetime)), callback(std::move(callback)) {}
	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const& request) override {
		if (stop.stop_requested() || !callback)
			return {};
		auto reply = std::make_shared<Reply>();
		agi::ui::MainAsyncIfAlive(lifetime, [reply, request, stop = stop, callback = callback] {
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

class AudioNotifications final : public agi::NotificationSink {
	std::function<void(std::string)> publish;

	public:
	explicit AudioNotifications(std::function<void(std::string)> publish) : publish(std::move(publish)) {}
	void ShowInfo(std::string const& title, std::string const& message) override { publish(title + ": " + message); }
	void ShowWarning(std::string const& title, std::string const& message) override { publish(title + ": " + message); }
	void ShowError(std::string const& title, std::string const& message) override { publish(title + ": " + message); }
};

std::string CurrentError() {
	try {
		throw;
	}
	catch (agi::Exception const& error) {
		return error.GetMessage();
	}
	catch (std::exception const& error) {
		return error.what();
	}
	catch (std::string const& error) {
		return error;
	}
	catch (char const *error) {
		return error ? error : _("Unknown audio error");
	}
	catch (...) {
		return _("Unknown audio error");
	}
}

}

struct AudioSession::Impl : std::enable_shared_from_this<Impl> {
	struct OpenOperation {
		media_open::MediaOpenRequest request;
		std::uint64_t generation = 0;
		std::stop_source cancellation;
		std::mutex progress_mutex;
		AudioOpenProgress progress;
		bool progress_queued = false;
	};
	struct PlayOperation {
		std::uint64_t generation = 0;
		std::uint64_t id = 0;
		std::int64_t start = 0;
		std::int64_t end = 0;
		std::stop_source cancellation;
	};
	struct WaveformOperation {
		AudioWaveformDataSnapshot initial;
		std::stop_source cancellation;
	};
	struct ContentOperation {
		AudioContentRequest request;
		AudioContentDataSnapshot initial;
		std::stop_source cancellation;
	};
	struct Source {
		std::unique_ptr<agi::AudioProvider> provider;
		// Reverse destruction order is required: the player borrows provider.
		std::unique_ptr<AudioPlayer> player;
		// The cache borrows display_source, which in turn borrows provider.
		std::unique_ptr<WaveformDisplaySource> display_source;
		std::unique_ptr<AudioWaveformSummaryCache> waveform_cache;
		// Joins its analysis thread before the borrowed provider is destroyed.
		std::unique_ptr<AudioContentSource> content;
		std::uint64_t generation = 0;
		void ReleasePlayer() noexcept {
			if (player) {
				try {
					player->Stop();
				}
				catch (...) { /* Destruction must still retire a failed output. */
				}
				player.reset();
			}
		}
		~Source() { ReleasePlayer(); }
	};
	struct PlaybackUpdate {
		std::uint64_t generation = 0;
		std::uint64_t revision = 0;
		std::uint64_t id = 0;
		std::chrono::steady_clock::time_point sampled_at{};
		std::int64_t decoded = 0;
		std::int64_t current = 0;
		std::int64_t start = 0;
		std::int64_t end = 0;
		bool starting = false;
		bool stopping = false;
		bool playing = false;
		bool completed = false;
		std::string error;
		bool operator==(PlaybackUpdate const&) const = default;
	};
	struct ClipExportOperation {
		AudioClipExportSnapshot result;
	};
	struct Work {
		std::shared_ptr<ClipExportOperation> clip_export;
		std::shared_ptr<OpenOperation> open;
		std::shared_ptr<PlayOperation> play;
		std::shared_ptr<WaveformOperation> waveform;
		std::shared_ptr<ContentOperation> content;
		std::optional<std::uint64_t> accept;
		std::shared_ptr<PlayOperation> update_end;
		std::int64_t end_sample = 0;
		bool close = false;
		bool stop = false;
		bool set_volume = false;
		bool cancel_waveform = false;
		bool cancel_content = false;
	};

	AudioSessionCallbacks callbacks;
	AudioSessionSourceFactory source_factory;
	AudioSessionPlayerFactory player_factory;
	agi::ui::Lifetime lifetime = agi::ui::MakeLifetime();
	AudioSessionSnapshot snapshot;
	AudioWaveformDataSnapshot waveform_snapshot;
	AudioContentDataSnapshot content_snapshot;
	AudioClipExportSnapshot clip_export_snapshot;
	std::shared_ptr<ClipExportOperation> current_clip_export;
	std::uint64_t next_clip_export_id = 0;
	std::shared_ptr<OpenOperation> current_open;
	std::shared_ptr<PlayOperation> current_play;
	std::shared_ptr<WaveformOperation> current_waveform;
	std::shared_ptr<ContentOperation> current_content;
	std::uint64_t next_generation = 0;
	std::uint64_t accepted_generation = 0;
	std::uint64_t next_playback_id = 0;
	std::uint64_t next_waveform_id = 0;
	std::uint64_t next_content_id = 0;
	bool shut_down = false;

	std::mutex mutex;
	std::condition_variable_any changed;
	Work pending;
	std::uint64_t revision = 0;
	double requested_volume = 1.0;
	std::optional<PlaybackUpdate> published;
	bool publication_queued = false;
	std::optional<AudioWaveformDataSnapshot> published_waveform;
	bool waveform_publication_queued = false;
	std::optional<AudioContentDataSnapshot> published_content;
	bool content_publication_queued = false;
	bool content_ready = false;
	std::jthread worker;

	// These objects are used and destroyed exclusively by the worker.
	std::unique_ptr<Source> source;
	std::unique_ptr<Source> candidate;
	std::shared_ptr<OpenOperation> candidate_open;
	PlaybackUpdate playback;
	std::optional<PlaybackUpdate> last_published;
	std::shared_ptr<WaveformOperation> waveform_operation;
	AudioWaveformDataSnapshot waveform_update;
	std::vector<AudioWaveformSummary> waveform_columns;
	std::optional<AudioWaveformDataSnapshot> last_waveform_published;
	std::shared_ptr<ContentOperation> content_operation;
	std::optional<AudioContentDataSnapshot> last_content_published;

	Impl(AudioSessionCallbacks callbacks, AudioSessionSourceFactory source_factory, AudioSessionPlayerFactory player_factory)
		: callbacks(std::move(callbacks)), source_factory(std::move(source_factory)), player_factory(std::move(player_factory)) {
		if (!this->source_factory) {
			this->source_factory = [](media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner,
									  agi::NotificationSink& notifications, std::shared_ptr<agi::SingleChoiceInteractionSink> choice) {
				if (!config::path)
					throw std::logic_error("Audio opening requires an initialized runtime path service");
				if (!agi::IsNonFilesystemMediaPath(request.path))
					agi::acs::CheckFileRead(request.path);
				return GetAudioProvider(request.path, request.preferred_provider.value_or(""), *config::path, runner, notifications, std::move(choice));
			};
		}
		if (!this->player_factory)
			this->player_factory = [](agi::AudioProvider *provider) { return AudioPlayerFactory::GetAudioPlayer(provider); };
	}

	void Notify() {
		if (!shut_down && callbacks.on_state_changed)
			callbacks.on_state_changed(snapshot);
	}

	void PublishProgress(std::shared_ptr<OpenOperation> const& operation, AudioOpenProgress progress) {
		{
			std::scoped_lock lock(operation->progress_mutex);
			operation->progress = std::move(progress);
			if (operation->progress_queued)
				return;
			operation->progress_queued = true;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation] {
			AudioOpenProgress progress;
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

	void PublishPlayback() {
		if (last_published == playback)
			return;
		last_published = playback;
		{
			std::scoped_lock lock(mutex);
			published = playback;
			if (publication_queued)
				return;
			publication_queued = true;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this()] {
			auto owner = weak.lock();
			if (!owner || owner->shut_down)
				return;
			PlaybackUpdate update;
			std::uint64_t revision;
			{
				std::scoped_lock lock(owner->mutex);
				update = std::move(*owner->published);
				owner->published.reset();
				owner->publication_queued = false;
				revision = owner->revision;
			}
			if (owner->accepted_generation != update.generation)
				return;
			owner->snapshot.decoded_samples = update.decoded;
			if (revision == update.revision) {
				owner->snapshot.playback_id = update.id;
				owner->snapshot.position_sampled_at = update.sampled_at;
				owner->snapshot.current_sample = update.current;
				owner->snapshot.range_start_sample = update.start;
				owner->snapshot.range_end_sample = update.end;
				owner->snapshot.starting = update.starting;
				owner->snapshot.stopping = update.stopping;
				owner->snapshot.playing = update.playing;
				owner->snapshot.completed = update.completed;
				bool const new_error = owner->snapshot.error != update.error && !update.error.empty();
				owner->snapshot.error = update.error;
				if (new_error && owner->callbacks.on_error)
					owner->callbacks.on_error(update.error);
			}
			owner->Notify();
		});
	}

	void NotifyWaveform() {
		if (!shut_down && callbacks.on_waveform_changed)
			callbacks.on_waveform_changed(waveform_snapshot);
	}

	void PublishWaveform() {
		if (last_waveform_published == waveform_update)
			return;
		last_waveform_published = waveform_update;
		{
			std::scoped_lock lock(mutex);
			published_waveform = waveform_update;
			if (waveform_publication_queued)
				return;
			waveform_publication_queued = true;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this()] {
			auto owner = weak.lock();
			if (!owner || owner->shut_down)
				return;
			AudioWaveformDataSnapshot update;
			{
				std::scoped_lock lock(owner->mutex);
				update = std::move(*owner->published_waveform);
				owner->published_waveform.reset();
				owner->waveform_publication_queued = false;
			}
			if (!owner->current_waveform || owner->current_waveform->cancellation.stop_requested() || owner->accepted_generation != update.source_generation || owner->current_waveform->initial.request_id != update.request_id)
				return;
			owner->waveform_snapshot = std::move(update);
			owner->NotifyWaveform();
		});
	}

	void NotifyContent() {
		if (!shut_down && callbacks.on_content_changed)
			callbacks.on_content_changed(content_snapshot);
	}

	void PublishContent(AudioContentDataSnapshot const& update) {
		if (last_content_published == update)
			return;
		last_content_published = update;
		{
			std::scoped_lock lock(mutex);
			published_content = update;
			if (content_publication_queued)
				return;
			content_publication_queued = true;
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this()] {
			auto owner = weak.lock();
			if (!owner || owner->shut_down)
				return;
			AudioContentDataSnapshot update;
			{
				std::scoped_lock lock(owner->mutex);
				update = std::move(*owner->published_content);
				owner->published_content.reset();
				owner->content_publication_queued = false;
			}
			// Worker generations can restart on a new source. The session source
			// and request identities also reject old viewports and queued errors.
			if (!owner->current_content || owner->current_content->cancellation.stop_requested() ||
				owner->accepted_generation != update.source_generation ||
				owner->current_content->initial.request_id != update.request_id)
				return;
			owner->content_snapshot = std::move(update);
			owner->NotifyContent();
		});
	}

	void RunContent(std::shared_ptr<ContentOperation> const& next) {
		if (next)
			content_operation = next;
		auto operation = content_operation;
		if (!operation || operation->cancellation.stop_requested() || !source ||
			source->generation != operation->initial.source_generation)
			return;
		try {
			if (next) {
				if (!source->content) {
					source->content = std::make_unique<AudioContentSource>(source->provider.get(), [this] {
						// No UI dispatch or synchronous owner wait from ContentWorker.
						// Source retirement joins it without holding this mutex.
						{
							std::scoped_lock lock(mutex);
							content_ready = true;
						}
						changed.notify_one();
					});
				}
				source->content->Request(operation->request, operation->initial.request_id, operation->initial.source_generation);
			}
			PublishContent(source->content->Poll());
		}
		catch (...) {
			// Analysis failures belong to the display request, not playback or
			// a successfully opened provider. A new request may retry explicitly.
			auto error = operation->initial;
			error.pending = false;
			error.error = CurrentError();
			PublishContent(error);
			content_operation.reset();
		}
	}

	// One cache block per turn leaves control commands and player polling ahead
	// of the next block. Partial decoding never admits an incomplete cache block.
	bool RunWaveform() {
		if (!waveform_operation)
			return false;
		auto operation = waveform_operation;
		if (operation->cancellation.stop_requested() || !source || source->generation != operation->initial.source_generation) {
			waveform_operation.reset();
			return false;
		}
		try {
			if (!source->waveform_cache) {
				source->display_source = std::make_unique<WaveformDisplaySource>(source->provider.get());
				source->waveform_cache = std::make_unique<AudioWaveformSummaryCache>();
				source->waveform_cache->SetPrefetchEnabled(false);
				source->waveform_cache->SetSource(source->display_source.get());
			}
			source->display_source->SetCancellation(operation->cancellation.get_token());
			source->waveform_cache->SetMillisecondsPerPixel(waveform_update.milliseconds_per_column);
			auto total = source->provider->GetNumSamples();
			auto decoded = std::clamp(source->provider->GetDecodedSamples(), std::int64_t{0}, total);
			auto rate = source->provider->GetSampleRate();
			// EOF clipping and exact block readiness are separate: the planner
			// follows the cache's fractional sample rounding at each block edge.
			auto file_columns = GetAudioDisplayRenderLength(waveform_update.first_column, waveform_update.column_count,
															total, total, rate, waveform_update.milliseconds_per_column, AudioWaveformSummaryBlock::width);
			auto range = PlanWaveformPrefetchBlocks(waveform_update.first_column, file_columns, decoded, total,
													rate, waveform_update.milliseconds_per_column, 0);
			int ready_limit = range ? static_cast<int>(std::min<std::int64_t>(file_columns,
																			  (static_cast<std::int64_t>(range->last) + 1) * AudioWaveformSummaryBlock::width - waveform_update.first_column))
									: 0;
			if (waveform_update.ready_columns < ready_limit) {
				auto ref = GetWaveformSummaryColumnRef(waveform_update.first_column + waveform_update.ready_columns);
				auto block = source->waveform_cache->Get(ref.block_index);
				if (operation->cancellation.stop_requested()) {
					waveform_operation.reset();
					return false;
				}
				if (!block)
					throw std::runtime_error(_("The waveform cache could not build the requested block"));
				auto count = std::min(static_cast<int>(AudioWaveformSummaryBlock::width - ref.summary_index), ready_limit - waveform_update.ready_columns);
				for (int i = 0; i < count; ++i)
					waveform_columns.push_back(block->summaries[ref.summary_index + static_cast<std::size_t>(i)]);
				waveform_update.ready_columns += count;
				waveform_update.columns = std::make_shared<std::vector<AudioWaveformSummary> const>(waveform_columns);
			}
			waveform_update.decoded_samples = decoded;
			waveform_update.pending = waveform_update.ready_columns < file_columns;
			PublishWaveform();
			if (!waveform_update.pending)
				waveform_operation.reset();
			return waveform_update.ready_columns < ready_limit;
		}
		catch (...) {
			if (!operation->cancellation.stop_requested()) {
				waveform_update.pending = false;
				waveform_update.error = CurrentError();
				PublishWaveform();
			}
			waveform_operation.reset();
			return false;
		}
	}

	void StopPlayer() {
		playback.starting = false;
		playback.completed = false;
		if (!source || !source->player) {
			playback.stopping = false;
			return;
		}
		source->player->CheckPlaybackError();
		if (source->player->IsPlaying())
			playback.current = source->player->GetCurrentPosition();
		source->player->CheckPlaybackError();
		source->player->Stop();
		playback.stopping = true;
	}

	void PollPlayer() {
		if (!source)
			return;
		playback.decoded = std::clamp(source->provider->GetDecodedSamples(), std::int64_t{0}, source->provider->GetNumSamples());
		if (!source->player)
			return;
		source->player->CheckPlaybackError();
		bool const playing = source->player->IsPlaying();
		if (playing) {
			playback.current = std::clamp(source->player->GetCurrentPosition(), std::int64_t{0}, source->provider->GetNumSamples());
			playback.sampled_at = std::chrono::steady_clock::now();
		}
		else {
			if (playback.playing && !playback.stopping) {
				playback.completed = true;
				playback.current = playback.end;
				playback.sampled_at = std::chrono::steady_clock::now();
			}
			playback.stopping = false;
		}
		playback.playing = playing;
		source->player->CheckPlaybackError();
	}

	void RunOpen(std::shared_ptr<OpenOperation> const& operation) {
		playback.error.clear();
		candidate.reset();
		candidate_open.reset();
		auto stop = operation->cancellation.get_token();
		AudioProgressRunner progress(stop, [this, operation](AudioOpenProgress value) { PublishProgress(operation, std::move(value)); });
		auto choice = std::make_shared<AudioChoiceSink>(stop, lifetime, callbacks.on_choice);
		AudioNotifications notifications([this, operation](std::string message) {
			agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation, message = std::move(message)] {
				if (auto owner = weak.lock(); owner && owner->current_open == operation && !operation->cancellation.stop_requested()) {
					owner->snapshot.error = message;
					if (owner->callbacks.on_error)
						owner->callbacks.on_error(message);
					owner->Notify();
				}
			});
		});
		AudioSessionSnapshot info;
		ClearLastAudioProviderSelectionReport();
		try {
			auto opened = project_session_ops::OpenAudioProvider(operation->request, [&] { return source_factory(operation->request, &progress, notifications, choice); }, GetLastAudioProviderSelectionReport);
			info.last_open = std::move(opened.result);
			if (opened.provider && !stop.stop_requested()) {
				auto prepared = std::make_unique<Source>();
				prepared->provider = std::move(opened.provider);
				prepared->generation = operation->generation;
				info.sample_rate = prepared->provider->GetSampleRate();
				info.total_samples = prepared->provider->GetNumSamples();
				if (info.sample_rate <= 0 || info.total_samples <= 0)
					throw agi::AudioProviderError(_("Audio provider returned an invalid sample rate or empty stream"));
				info.decoded_samples = std::clamp(prepared->provider->GetDecodedSamples(), std::int64_t{0}, info.total_samples);
				info.storage_kind = prepared->provider->GetMemoryStats().storage_kind;
				prepared->player = player_factory(prepared->provider.get());
				if (!prepared->player)
					throw AudioPlayerOpenError("Audio player factory returned null");
				if (stop.stop_requested())
					return;
				candidate = std::move(prepared);
				candidate_open = operation;
			}
		}
		catch (...) {
			info.last_open = media_open::Failed(media_open::MediaKind::Audio, media_open::OpenStatus::Error, CurrentError(), GetLastAudioProviderSelectionReport());
		}
		if (stop.stop_requested())
			return;
		if (!info.last_open.opened)
			playback.error = info.last_open.error;
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation, info = std::move(info)]() mutable {
			auto owner = weak.lock();
			if (!owner || owner->current_open != operation || operation->cancellation.stop_requested())
				return;
			owner->current_open.reset();
			owner->snapshot.opening = false;
			owner->snapshot.opening_path.clear();
			owner->snapshot.progress = {};
			owner->snapshot.last_open = std::move(info.last_open);
			if (owner->snapshot.last_open.opened) {
				owner->accepted_generation = operation->generation;
				owner->snapshot.source_generation = operation->generation;
				owner->snapshot.playback_id = 0;
				owner->snapshot.position_sampled_at = {};
				owner->snapshot.loaded = true;
				owner->snapshot.path = operation->request.path;
				owner->snapshot.selected_provider = owner->snapshot.last_open.selected_provider;
				owner->snapshot.storage_kind = std::move(info.storage_kind);
				owner->snapshot.sample_rate = info.sample_rate;
				owner->snapshot.total_samples = info.total_samples;
				owner->snapshot.decoded_samples = info.decoded_samples;
				owner->snapshot.current_sample = 0;
				owner->snapshot.range_start_sample = 0;
				owner->snapshot.range_end_sample = 0;
				owner->snapshot.starting = owner->snapshot.stopping = owner->snapshot.playing = owner->snapshot.completed = false;
				owner->snapshot.error.clear();
				{
					std::scoped_lock lock(owner->mutex);
					owner->pending.accept = operation->generation;
				}
				owner->changed.notify_one();
			}
			else {
				owner->snapshot.error = owner->snapshot.last_open.error;
				if (!owner->snapshot.error.empty() && owner->callbacks.on_error)
					owner->callbacks.on_error(owner->snapshot.error);
			}
			owner->Notify();
		});
	}

	void RunPlay(std::shared_ptr<PlayOperation> const& operation) {
		if (!source || source->generation != operation->generation || operation->cancellation.stop_requested())
			return;
		playback.id = operation->id;
		playback.sampled_at = {};
		StopPlayer();
		playback.start = operation->start;
		playback.end = operation->end;
		playback.current = operation->start;
		playback.error.clear();
		if (operation->end > source->provider->GetDecodedSamples()) {
			playback.error = _("Audio cache is not ready for the selected range; wait for decoding before playing");
			return;
		}
		if (!source->player) {
			source->player = player_factory(source->provider.get());
			if (!source->player)
				throw AudioPlayerOpenError("Audio player factory returned null");
			double volume;
			{
				std::scoped_lock lock(mutex);
				volume = requested_volume;
			}
			source->player->SetVolume(volume);
		}
		playback.starting = true;
		PublishPlayback();
		source->player->PlayWithCancellation(operation->start, operation->end - operation->start, operation->cancellation.get_token());
		playback.starting = false;
		if (operation->cancellation.stop_requested()) {
			StopPlayer();
			return;
		}
		playback.stopping = false;
		source->player->CheckPlaybackError();
		playback.playing = source->player->IsPlaying();
		source->player->CheckPlaybackError();
		// A very short valid range can finish before the start acknowledgement
		// reaches this worker. The strict error check distinguishes device loss.
		if (!playback.playing) {
			playback.completed = true;
			playback.current = playback.end;
			playback.sampled_at = std::chrono::steady_clock::now();
		}
	}

	void RunClipExport(std::shared_ptr<ClipExportOperation> const& operation) {
		auto& result = operation->result;
		auto *export_source = source && source->generation == result.source_generation ? source.get() : candidate && candidate->generation == result.source_generation ? candidate.get()
																																									   : nullptr;
		if (!export_source)
			throw std::logic_error("An accepted audio clip lost its owned source");
		try {
			agi::SaveAudioClip(*export_source->provider, result.path, result.start_ms, result.end_ms);
			result.status = AudioClipExportStatus::Completed;
		}
		catch (...) {
			result.status = AudioClipExportStatus::Failed;
			result.error = CurrentError();
		}
		agi::ui::MainAsyncIfAlive(lifetime, [weak = weak_from_this(), operation] {
			auto owner = weak.lock();
			if (!owner || owner->shut_down || owner->current_clip_export != operation)
				return;
			owner->clip_export_snapshot = operation->result;
			owner->current_clip_export.reset();
			if (owner->callbacks.on_clip_export_changed)
				owner->callbacks.on_clip_export_changed(owner->clip_export_snapshot);
		});
	}

	void StartWorker() {
		worker = std::jthread([this](std::stop_token const& stop) {
			bool more_waveform_work = false;
			while (true) {
				Work work;
				bool stop_after_work;
				double volume;
				{
					std::unique_lock lock(mutex);
					auto has_work = [&] { return pending.clip_export || pending.open || pending.play || pending.accept || pending.update_end || pending.close || pending.stop || pending.set_volume || pending.waveform || pending.cancel_waveform || pending.content || pending.cancel_content || content_ready; };
					if (source || candidate)
						changed.wait_for(lock, stop, std::chrono::milliseconds(more_waveform_work ? 0 : 25), has_work);
					else
						changed.wait(lock, stop, has_work);
					work = std::move(pending);
					stop_after_work = stop.stop_requested();
					pending = {};
					content_ready = false;
					playback.revision = revision;
					volume = requested_volume;
				}
				if (work.clip_export)
					RunClipExport(work.clip_export);
				if (stop_after_work)
					break;
				if (work.cancel_waveform) {
					waveform_operation.reset();
					waveform_columns.clear();
				}
				// Retirement must not depend on an ordinary Stop call succeeding.
				if (work.close) {
					candidate.reset();
					candidate_open.reset();
					source.reset();
					playback = {.revision = playback.revision};
				}
				try {
					if (work.stop) {
						playback.id = 0;
						playback.sampled_at = {};
						StopPlayer();
					}
					if (work.accept && candidate && candidate->generation == *work.accept) {
						source = std::move(candidate);
						candidate_open.reset();
						playback = {.generation = source->generation, .revision = playback.revision};
						source->player->SetVolume(volume);
					}
					if (candidate_open && candidate_open->cancellation.stop_requested()) {
						candidate.reset();
						candidate_open.reset();
					}
					if (work.set_volume && source && source->player)
						source->player->SetVolume(volume);
					if (work.play)
						RunPlay(work.play);
					if (work.update_end && !work.update_end->cancellation.stop_requested() && source && source->player &&
						source->generation == work.update_end->generation && playback.id == work.update_end->id && source->player->IsPlaying()) {
						if (work.end_sample > source->provider->GetDecodedSamples())
							throw agi::InvalidInputException(_("Audio cache is not ready for the extended selection"));
						source->player->SetEndPosition(work.end_sample);
						playback.end = work.end_sample;
					}
					PollPlayer();
				}
				catch (...) {
					playback.starting = false;
					playback.stopping = false;
					playback.playing = false;
					playback.completed = false;
					playback.error = CurrentError();
					PublishPlayback();
					if (source)
						source->ReleasePlayer();
				}
				// Output failure must not discard a replacement open extracted in
				// the same batch and leave the UI waiting for a lost completion.
				if (work.cancel_content) {
					content_operation.reset();
					last_content_published.reset();
					// Stop/close the output first: a native analysis read can delay
					// joining, but must not delay an already requested audio stop.
					if (source)
						source->content.reset();
				}
				if (work.open && !work.open->cancellation.stop_requested())
					RunOpen(work.open);
				PublishPlayback();
				if (work.waveform) {
					waveform_operation = std::move(work.waveform);
					waveform_update = waveform_operation->initial;
					waveform_columns.clear();
				}
				more_waveform_work = RunWaveform();
				RunContent(work.content);
			}
			waveform_operation.reset();
			waveform_columns.clear();
			content_operation.reset();
			last_content_published.reset();
			candidate.reset();
			candidate_open.reset();
			source.reset();
		});
	}

	void RequireActive() const {
		if (shut_down)
			throw std::logic_error("The audio session has shut down");
	}

	void CancelPlayback() {
		if (current_play)
			current_play->cancellation.request_stop();
		current_play.reset();
		snapshot.playback_id = 0;
		snapshot.position_sampled_at = {};
		snapshot.starting = false;
		snapshot.stopping = snapshot.loaded;
		snapshot.completed = false;
	}

	void InvalidateWaveform(bool clear) {
		if (current_waveform)
			current_waveform->cancellation.request_stop();
		current_waveform.reset();
		if (clear)
			waveform_snapshot = {};
		else {
			waveform_snapshot.request_id = 0;
			waveform_snapshot.pending = false;
		}
		{
			std::scoped_lock lock(mutex);
			pending.waveform.reset();
			pending.cancel_waveform = true;
		}
	}

	std::uint64_t RequestWaveform(int first_column, int column_count, double milliseconds_per_column) {
		RequireActive();
		if (!snapshot.loaded || snapshot.opening)
			throw agi::InvalidInputException(_("Open an audio source before requesting a waveform"));
		if (first_column < 0 || column_count <= 0 || column_count > 8192 || first_column > std::numeric_limits<int>::max() - column_count || !std::isfinite(milliseconds_per_column) || milliseconds_per_column < 1000.0 / snapshot.sample_rate || milliseconds_per_column > 1000.0)
			throw agi::InvalidInputException(_("Waveform requests require 1..8192 nonnegative columns and one sample..1000 milliseconds per column"));
		InvalidateWaveform(true);
		auto operation = std::make_shared<WaveformOperation>();
		operation->initial = {.request_id = ++next_waveform_id,
							  .source_generation = accepted_generation,
							  .first_column = first_column,
							  .column_count = column_count,
							  .milliseconds_per_column = milliseconds_per_column,
							  .decoded_samples = snapshot.decoded_samples,
							  .pending = true};
		current_waveform = operation;
		waveform_snapshot = operation->initial;
		{
			std::scoped_lock lock(mutex);
			pending.waveform = operation;
		}
		changed.notify_one();
		NotifyWaveform();
		return operation->initial.request_id;
	}

	void CancelWaveform() {
		if (shut_down)
			return;
		InvalidateWaveform(false);
		changed.notify_one();
		NotifyWaveform();
	}

	void InvalidateContent(bool clear) {
		if (current_content)
			current_content->cancellation.request_stop();
		current_content.reset();
		if (clear)
			content_snapshot = {};
		else {
			content_snapshot.request_id = 0;
			content_snapshot.pending = false;
		}
		{
			std::scoped_lock lock(mutex);
			pending.content.reset();
			pending.cancel_content = true;
		}
	}

	std::uint64_t RequestContent(AudioContentRequest request) {
		RequireActive();
		if (!snapshot.loaded || snapshot.opening)
			throw agi::InvalidInputException(_("Open an audio source before requesting content"));
		ValidateAudioContentRequest(request, snapshot.sample_rate);
		if (current_content)
			current_content->cancellation.request_stop();
		auto operation = std::make_shared<ContentOperation>();
		// Internal ContentWorker generations are assigned on the session worker,
		// never accepted from the UI caller or reused across source lifetimes.
		request.viewport.generation = {};
		operation->request = std::move(request);
		operation->initial = {.request_id = ++next_content_id,
							  .source_generation = accepted_generation,
							  .viewport = operation->request.viewport,
							  .spectrum_band_plan = operation->request.spectrum_band_plan,
							  .tiles = {},
							  .decoded_samples = snapshot.decoded_samples,
							  .pending = true,
							  .error = {}};
		current_content = operation;
		content_snapshot = operation->initial;
		{
			std::scoped_lock lock(mutex);
			pending.content = operation;
		}
		changed.notify_one();
		NotifyContent();
		return operation->initial.request_id;
	}

	void CancelContent() {
		if (shut_down)
			return;
		InvalidateContent(false);
		changed.notify_one();
		NotifyContent();
	}

	void Open(agi::fs::path path, std::string preferred) {
		RequireActive();
		if (current_open)
			current_open->cancellation.request_stop();
		CancelPlayback();
		InvalidateWaveform(true);
		InvalidateContent(true);
		auto operation = std::make_shared<OpenOperation>();
		operation->request.kind = media_open::MediaKind::Audio;
		operation->request.path = std::move(path);
		operation->request.preferred_provider = std::move(preferred);
		operation->generation = ++next_generation;
		current_open = operation;
		++snapshot.open_revision;
		snapshot.opening = true;
		snapshot.opening_path = operation->request.path;
		snapshot.progress = {};
		snapshot.last_open = {.kind = media_open::MediaKind::Audio};
		snapshot.error.clear();
		{
			std::scoped_lock lock(mutex);
			++revision;
			pending.open = operation;
			pending.play.reset();
			pending.stop = true;
		}
		changed.notify_one();
		NotifyWaveform();
		NotifyContent();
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
		snapshot.last_open = media_open::Failed(media_open::MediaKind::Audio, media_open::OpenStatus::Cancelled, {});
		changed.notify_one();
		Notify();
	}

	std::uint64_t SaveClip(agi::fs::path path, std::int64_t start_ms, std::int64_t end_ms) {
		RequireActive();
		if (!snapshot.loaded || snapshot.opening)
			throw agi::InvalidInputException(_("Open an audio source before saving a clip"));
		if (current_clip_export)
			throw agi::InvalidInputException(_("An audio clip is already being saved"));
		if (path.empty() || start_ms < 0 || end_ms < 0 || start_ms > std::numeric_limits<int>::max() || end_ms > std::numeric_limits<int>::max())
			throw agi::InvalidInputException(_("Audio clip export requires a destination and nonnegative 32-bit milliseconds"));
		auto operation = std::make_shared<ClipExportOperation>();
		operation->result = {.request_id = ++next_clip_export_id,
							 .source_generation = accepted_generation,
							 .source_path = snapshot.path,
							 .path = std::move(path),
							 .start_ms = static_cast<int>(start_ms),
							 .end_ms = static_cast<int>(end_ms),
							 .status = AudioClipExportStatus::Running};
		current_clip_export = operation;
		clip_export_snapshot = operation->result;
		{
			std::scoped_lock lock(mutex);
			pending.clip_export = operation;
		}
		changed.notify_one();
		if (callbacks.on_clip_export_changed)
			callbacks.on_clip_export_changed(clip_export_snapshot);
		return operation->result.request_id;
	}

	std::uint64_t PlayRange(std::int64_t start_ms, std::int64_t end_ms) {
		RequireActive();
		if (!snapshot.loaded || snapshot.opening)
			throw agi::InvalidInputException(_("Open an audio source before playing a range"));
		if (start_ms < 0 || end_ms <= start_ms || end_ms > std::numeric_limits<int>::max())
			throw agi::InvalidInputException(_("Audio playback requires a positive, ordered range of 32-bit milliseconds"));
		auto start = (start_ms * snapshot.sample_rate + 999) / 1000;
		// Match AudioController: round the start and duration separately, then
		// clip their sample range to the actual source extent.
		auto end = std::min(start + ((end_ms - start_ms) * snapshot.sample_rate + 999) / 1000, snapshot.total_samples);
		if (start >= end)
			throw agi::InvalidInputException(_("The selected range is outside the audio source"));
		CancelPlayback();
		InvalidateWaveform(false);
		auto operation = std::make_shared<PlayOperation>();
		operation->generation = accepted_generation;
		operation->id = ++next_playback_id;
		operation->start = start;
		operation->end = end;
		current_play = operation;
		snapshot.playback_id = operation->id;
		snapshot.starting = true;
		snapshot.stopping = false;
		snapshot.playing = false;
		snapshot.current_sample = start;
		snapshot.range_start_sample = start;
		snapshot.range_end_sample = end;
		snapshot.error.clear();
		{
			std::scoped_lock lock(mutex);
			++revision;
			pending.play = operation;
		}
		changed.notify_one();
		NotifyWaveform();
		Notify();
		return operation->id;
	}

	bool UpdatePlaybackEnd(std::uint64_t playback_id, std::int64_t end_ms) {
		RequireActive();
		if (!snapshot.loaded || snapshot.opening || !current_play || current_play->id != playback_id ||
			snapshot.playback_id != playback_id || snapshot.stopping || (!snapshot.starting && !snapshot.playing))
			return false;
		if (end_ms < 0 || end_ms > std::numeric_limits<int>::max())
			throw agi::InvalidInputException(_("Audio selection end requires nonnegative 32-bit milliseconds"));
		auto end = std::min((end_ms * snapshot.sample_rate + 999) / 1000, snapshot.total_samples);
		if (end > snapshot.decoded_samples)
			throw agi::InvalidInputException(_("Audio cache is not ready for the extended selection"));
		if (end <= snapshot.range_start_sample) {
			Stop();
			return true;
		}
		{
			std::scoped_lock lock(mutex);
			++revision;
			pending.update_end = current_play;
			pending.end_sample = end;
		}
		changed.notify_one();
		return true;
	}

	void Stop() {
		if (shut_down)
			return;
		CancelPlayback();
		InvalidateWaveform(false);
		{
			std::scoped_lock lock(mutex);
			++revision;
			pending.play.reset();
			pending.stop = true;
		}
		changed.notify_one();
		NotifyWaveform();
		Notify();
	}

	void SetVolume(double volume) {
		RequireActive();
		if (!std::isfinite(volume) || volume < 0.0 || volume > 8.0)
			throw agi::InvalidInputException(_("Audio gain must be between zero and eight"));
		snapshot.volume = volume;
		{
			std::scoped_lock lock(mutex);
			requested_volume = volume;
			pending.set_volume = true;
		}
		changed.notify_one();
		Notify();
	}

	void Close() {
		if (current_open)
			current_open->cancellation.request_stop();
		current_open.reset();
		CancelPlayback();
		InvalidateWaveform(true);
		InvalidateContent(true);
		accepted_generation = 0;
		auto const volume = snapshot.volume;
		auto const open_revision = snapshot.open_revision + 1;
		snapshot = {.stopping = snapshot.loaded, .volume = volume};
		snapshot.open_revision = open_revision;
		{
			std::scoped_lock lock(mutex);
			++revision;
			pending = {.clip_export = std::move(pending.clip_export), .close = true, .stop = true, .cancel_waveform = true, .cancel_content = true};
		}
		changed.notify_one();
		NotifyWaveform();
		NotifyContent();
		Notify();
	}

	void Shutdown() {
		if (shut_down)
			return;
		shut_down = true;
		Close();
		worker.request_stop();
		changed.notify_one();
		if (worker.joinable())
			worker.join();
		if (current_clip_export) {
			clip_export_snapshot = current_clip_export->result;
			current_clip_export.reset();
		}
		lifetime.reset();
	}
};

AudioSession::AudioSession(AudioSessionCallbacks callbacks, AudioSessionSourceFactory source_factory, AudioSessionPlayerFactory player_factory)
	: impl(std::make_shared<Impl>(std::move(callbacks), std::move(source_factory), std::move(player_factory))) {
	agi::ui::VerifyAccess();
	impl->StartWorker();
}

AudioSession::~AudioSession() { Shutdown(); }

void AudioSession::Open(agi::fs::path path, std::string preferred_provider) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Open(std::move(path), std::move(preferred_provider));
}
void AudioSession::CancelOpen() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelOpen();
}
std::uint64_t AudioSession::SaveClip(agi::fs::path path, std::int64_t start_ms, std::int64_t end_ms) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->SaveClip(std::move(path), start_ms, end_ms);
}
AudioClipExportSnapshot const& AudioSession::ClipExportSnapshot() const {
	agi::ui::VerifyAccess();
	return impl->clip_export_snapshot;
}
std::uint64_t AudioSession::PlayRange(std::int64_t start_ms, std::int64_t end_ms) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->PlayRange(start_ms, end_ms);
}
bool AudioSession::UpdatePlaybackEnd(std::uint64_t playback_id, std::int64_t end_ms) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->UpdatePlaybackEnd(playback_id, end_ms);
}
void AudioSession::Stop() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Stop();
}
void AudioSession::SetVolume(double volume) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->SetVolume(volume);
}
std::uint64_t AudioSession::RequestWaveform(int first_column, int column_count, double milliseconds_per_column) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->RequestWaveform(first_column, column_count, milliseconds_per_column);
}
void AudioSession::CancelWaveform() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelWaveform();
}
AudioWaveformDataSnapshot const& AudioSession::WaveformSnapshot() const {
	agi::ui::VerifyAccess();
	return impl->waveform_snapshot;
}
std::uint64_t AudioSession::RequestContent(AudioContentRequest request) {
	agi::ui::VerifyAccess();
	auto owner = impl;
	return owner->RequestContent(std::move(request));
}
void AudioSession::CancelContent() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->CancelContent();
}
AudioContentDataSnapshot const& AudioSession::ContentSnapshot() const {
	agi::ui::VerifyAccess();
	return impl->content_snapshot;
}
void AudioSession::Close() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Close();
}
void AudioSession::Shutdown() {
	agi::ui::VerifyAccess();
	auto owner = impl;
	owner->Shutdown();
}
AudioSessionSnapshot const& AudioSession::Snapshot() const {
	agi::ui::VerifyAccess();
	return impl->snapshot;
}

}
