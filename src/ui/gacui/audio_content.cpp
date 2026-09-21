#include "audio_content.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/exception.h>

#include <algorithm>
#include <atomic>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>

namespace aegisub::gacui {
namespace {

namespace audio = aegisub::skia::audio;
constexpr std::uint32_t maximum_columns = 8192;
constexpr int maximum_spectrum_height = 8192;
constexpr double maximum_milliseconds_per_column = 2000.0;

bool ValidAnalysisEnums(audio::ContentAnalysisConfig const& analysis) {
	return (analysis.kind == audio::ContentKind::Waveform || analysis.kind == audio::ContentKind::Spectrum) &&
		   (analysis.source_mode == audio::ContentSourceMode::FloatInterleaved || analysis.source_mode == audio::ContentSourceMode::Int16Mono) &&
		   (analysis.mix_policy == AudioMixPolicy::MonoAverage || analysis.mix_policy == AudioMixPolicy::MonoMaxAbs) &&
		   (analysis.spectrum_channel_mode == audio::SpectrumChannelMode::MixedMono ||
			analysis.spectrum_channel_mode == audio::SpectrumChannelMode::PerBinMaxPower ||
			analysis.spectrum_channel_mode == audio::SpectrumChannelMode::PerBinAveragePower);
}

std::uint32_t SpectrumHeight(AudioContentRequest const& request) {
	return request.spectrum_band_plan ? static_cast<std::uint32_t>(request.spectrum_band_plan->output_height) : 0;
}

}

void ValidateAudioContentRequest(AudioContentRequest const& request, int sample_rate) {
	auto const& analysis = request.analysis;
	auto viewport = request.viewport;
	viewport.generation = {.provider = 1, .analysis = 1};
	if (sample_rate <= 0 || !ValidAnalysisEnums(analysis) || !analysis.IsValid() ||
		analysis.milliseconds_per_pixel > maximum_milliseconds_per_column)
		throw agi::InvalidInputException("Audio content requires valid analysis settings and a positive sample rate");
	if (viewport.kind != analysis.kind || viewport.column_count == 0 || viewport.column_count > maximum_columns ||
		viewport.first_column > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) - viewport.column_count ||
		viewport.prefetch_tile_count > audio::kMaximumContentPrefetchTileCount || request.cache_budget_bytes == 0)
		throw agi::InvalidInputException("Audio content requires 1..8192 columns, representable column coordinates and a positive cache budget");
	if (analysis.kind == audio::ContentKind::Waveform) {
		if (viewport.spectrum_bin_count != 0 || request.spectrum_band_plan)
			throw agi::InvalidInputException("Waveform content cannot include spectrum bins or a band plan");
	}
	else if (viewport.spectrum_bin_count != (std::size_t{1} << analysis.spectrum_derivation_size) ||
			 !request.spectrum_band_plan || request.spectrum_band_plan->output_height > maximum_spectrum_height ||
			 !request.spectrum_band_plan->IsValid() || request.spectrum_band_plan->bin_count != viewport.spectrum_bin_count)
		throw agi::InvalidInputException("Spectrum content requires a matching valid band plan with at most 8192 rows");

	auto const tiles = audio::PlanVisibleContentTiles(viewport);
	if (tiles.empty())
		throw agi::InvalidInputException("Audio content viewport could not be planned");
	// Include the final tile and adjacent prefetch when checking sample-coordinate
	// representability. Actual FFT windows and tile generation remain shared code.
	auto const end_column = (tiles.back().tile_index + 1 + viewport.prefetch_tile_count) * viewport.tile_column_count;
	auto const sample_end = static_cast<long double>(end_column) * analysis.milliseconds_per_pixel * sample_rate / 1000.0L +
							2.0L * viewport.spectrum_bin_count + 1;
	if (sample_end >= static_cast<long double>(std::numeric_limits<std::int64_t>::max()))
		throw agi::InvalidInputException("Audio content sample coordinates exceed the supported range");
	if (!audio::PlanContentCacheBudget(viewport, request.cache_budget_bytes, SpectrumHeight(request)).valid)
		throw agi::InvalidInputException("Audio content cache budget could not be planned");
}

class AudioContentSource::Impl final {
	agi::AudioProvider *provider;
	std::function<void()> wake;
	std::mutex failure_mutex;
	std::optional<audio::ContentWorkerFailure> failure;
	std::atomic<bool> content_changed{false};
	AudioContentDataSnapshot snapshot;
	std::int64_t requested_decoded_samples = 0;
	std::vector<audio::ContentTileKey> visible_tiles;
	// Destroy/join before any callback state or the externally owned provider.
	std::unique_ptr<audio::ContentWorker> worker;

	void Notify() {
		content_changed.store(true, std::memory_order_release);
		if (wake)
			wake();
	}

	std::int64_t DecodedSamples() const {
		return std::clamp(provider->GetDecodedSamples(), std::int64_t{0}, provider->GetNumSamples());
	}

	public:
	Impl(agi::AudioProvider *provider, std::function<void()> wake) : provider(provider), wake(std::move(wake)) {
		// Mirror ContentAnalyzer's existing input contract so unsupported source
		// shapes fail explicitly instead of leaving an invalid tile pending.
		if (!provider || provider->GetSampleRate() <= 0 || provider->GetNumSamples() <= 0 ||
			provider->GetChannels() <= 0 || provider->GetChannels() > 256)
			throw agi::InvalidInputException("Audio content requires a valid source with 1..256 channels");
		worker = std::make_unique<audio::ContentWorker>(
			[this](audio::ContentGeneration) { Notify(); },
			[this](audio::ContentWorkerFailure next) {
				{
					std::scoped_lock lock(failure_mutex);
					failure = std::move(next);
				}
				Notify();
			});
		worker->SetProvider(provider);
	}

	void Request(AudioContentRequest request, std::uint64_t request_id, std::uint64_t source_generation) {
		ValidateAudioContentRequest(request, provider->GetSampleRate());
		// Per-bin channel reductions are identical to mono analysis when the
		// accepted display source has only one channel. Keep the user's saved
		// preference, but honor ContentAnalyzer's multi-channel-only contract.
		if (request.analysis.source_mode == audio::ContentSourceMode::Int16Mono || provider->GetChannels() == 1)
			request.analysis.spectrum_channel_mode = audio::SpectrumChannelMode::MixedMono;
		if (request_id == 0 || source_generation == 0)
			throw agi::InvalidInputException("Audio content requires a current source and request identity");
		request.viewport.generation = worker->SetAnalysis(request.analysis);
		auto const budget = audio::PlanContentCacheBudget(request.viewport, request.cache_budget_bytes, SpectrumHeight(request));
		worker->SetCacheBudgets({.content_bytes = budget.content_budget_bytes,
								 .upload_payload_bytes = budget.payload_budget_bytes,
								 .spectrum_analysis_bytes = budget.spectrum_analysis_budget_bytes});
		visible_tiles = audio::PlanVisibleContentTiles(request.viewport);
		snapshot = {.request_id = request_id,
					.source_generation = source_generation,
					.viewport = request.viewport,
					.spectrum_band_plan = std::move(request.spectrum_band_plan),
					.tiles = {},
					.decoded_samples = DecodedSamples(),
					.pending = true,
					.error = {}};
		{
			std::scoped_lock lock(failure_mutex);
			failure.reset();
		}
		content_changed.store(true, std::memory_order_release);
		requested_decoded_samples = snapshot.decoded_samples;
		worker->Request(snapshot.viewport, snapshot.spectrum_band_plan);
	}

	AudioContentDataSnapshot const& Poll() {
		if (snapshot.request_id == 0)
			return snapshot;
		auto const decoded = DecodedSamples();
		bool const frontier_changed = decoded != snapshot.decoded_samples;
		bool const changed = content_changed.exchange(false, std::memory_order_acq_rel);
		snapshot.decoded_samples = decoded;
		auto const metrics = worker->Metrics();
		std::optional<audio::ContentWorkerFailure> next_failure;
		{
			std::scoped_lock lock(failure_mutex);
			next_failure = std::exchange(failure, {});
		}
		if (next_failure && worker->IsFailureCurrent(*next_failure)) {
			snapshot.error = std::move(next_failure->message);
			snapshot.pending = false;
		}
		// A worker publishes failures before marking its plan idle. Read the
		// mailbox after the idle observation, so automatic frontier refresh never
		// supersedes an error still being delivered by the preceding plan.
		if (decoded != requested_decoded_samples && !metrics.build_active && !metrics.request_pending &&
			snapshot.pending && snapshot.error.empty()) {
			worker->Request(snapshot.viewport, snapshot.spectrum_band_plan);
			requested_decoded_samples = decoded;
		}
		if (changed || frontier_changed || next_failure) {
			std::vector<std::shared_ptr<audio::ContentUploadPayload const>> tiles;
			tiles.reserve(visible_tiles.size());
			for (auto const& key : visible_tiles) {
				if (auto payload = worker->FindPayload(audio::MakeContentUploadPayloadKey(key, snapshot.spectrum_band_plan.get())))
					tiles.push_back(std::move(payload));
			}
			snapshot.tiles = std::move(tiles);
			snapshot.pending = snapshot.error.empty() && snapshot.tiles.size() != visible_tiles.size();
		}
		return snapshot;
	}
};

AudioContentSource::AudioContentSource(agi::AudioProvider *provider, std::function<void()> wake)
	: impl(std::make_unique<Impl>(provider, std::move(wake))) {}
AudioContentSource::~AudioContentSource() = default;
void AudioContentSource::Request(AudioContentRequest request, std::uint64_t request_id, std::uint64_t source_generation) {
	impl->Request(std::move(request), request_id, source_generation);
}
AudioContentDataSnapshot const& AudioContentSource::Poll() { return impl->Poll(); }

}
