#pragma once

#include "skia/audio/skia_audio_content_worker.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace agi {
class AudioProvider;
}

namespace aegisub::gacui {

struct AudioContentRequest {
	skia::audio::ContentAnalysisConfig analysis;
	skia::audio::ContentViewportRequest viewport;
	std::shared_ptr<skia::audio::SpectrumBandPlan const> spectrum_band_plan;
	std::size_t cache_budget_bytes = skia::audio::kDefaultContentCacheBudgetBytes;
	bool operator==(AudioContentRequest const&) const = default;
};

struct AudioContentDataSnapshot {
	std::uint64_t request_id = 0;
	std::uint64_t source_generation = 0;
	// The actual worker generation, not the caller's provisional generation.
	skia::audio::ContentViewportRequest viewport;
	std::shared_ptr<skia::audio::SpectrumBandPlan const> spectrum_band_plan;
	// Ready visible tiles in viewport order. Missing tiles are not silent audio.
	std::vector<std::shared_ptr<skia::audio::ContentUploadPayload const>> tiles;
	std::int64_t decoded_samples = 0;
	bool pending = false;
	std::string error;
	bool operator==(AudioContentDataSnapshot const&) const = default;
};

// Throws InvalidInputException before a UI request is queued. Caller generation
// is ignored. Viewports use 1..8192 columns in the int32 column domain, up to
// 8192 spectrum rows, and positive milliseconds/column no greater than 2000.
void ValidateAudioContentRequest(AudioContentRequest const& request, int sample_rate);

// Owned and controlled only by the AudioSession worker. The provider must
// outlive this object; destruction synchronously joins its ContentWorker.
// Wake runs on the content worker: it must not throw, wait, or access UI state.
// Poll produces immutable payload snapshots and never performs audio reads.
class AudioContentSource final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	AudioContentSource(agi::AudioProvider *provider, std::function<void()> wake);
	~AudioContentSource();
	AudioContentSource(AudioContentSource const&) = delete;
	AudioContentSource& operator=(AudioContentSource const&) = delete;

	void Request(AudioContentRequest request, std::uint64_t request_id, std::uint64_t source_generation);
	[[nodiscard]] AudioContentDataSnapshot const& Poll();
};

}
