#pragma once

#include "audio_display_analysis.h"

#include <libaegisub/fs_fwd.h>

#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace agi {
class AudioProvider;
}

struct AudioWaveformSummaryBlock;

[[nodiscard]] constexpr int SpectrumThreadLimit(int64_t setting, unsigned processors) {
	if (setting == 0) {
		if (processors >= 8) return 3;
		if (processors >= 4) return 2;
		return 1;
	}
	return setting == 2 || setting == 3 ? static_cast<int>(setting) : 1;
}

struct AudioAnalysisRequest {
	int first = 0;
	int count = 0;
	double pixel_ms = 0;
	bool spectrum = false;
	unsigned size = 9;
	unsigned distance = 6;
	AudioSpectrumInputFormat format = AudioSpectrumInputFormat::Int16Mono;
	AudioSpectrumMonoMixMode mix = AudioSpectrumMonoMixMode::MonoAverage;
	int zoom_factor = 0;
	int direction = 1;
	bool prefetch = false;
	int spectrum_threads = 1; ///< Includes the analysis worker.
	/// Upper bound for a full column, before clipping to the end of the source.
	[[nodiscard]] double SpectrumWindowsPerColumn(int sample_rate) const;
	bool operator==(AudioAnalysisRequest const&) const = default;
};

struct AudioAnalysisMetrics {
	uint64_t transforms = 0, reads = 0, frames_read = 0, hits = 0, evictions = 0, failures = 0, cancellations = 0;
	uint64_t prefetched = 0, consumed_prefetch = 0, unused_prefetch = 0, waiting = 0, coalesced = 0;
	uint64_t prefetch_transforms = 0, prefetch_requests = 0, queued_us = 0, dispatches = 0;
	uint64_t helper_groups = 0, parallel_transforms = 0;
	bool prefetch_enabled = false;
	size_t entries = 0, resident_bytes = 0, index_bytes = 0, borrowed_bytes = 0, inflight_bytes = 0, scratch_bytes = 0;
	size_t budget = 64u << 20, effective_budget = 64u << 20, peak_bytes = 0;
};

enum class AudioAnalysisStatus : std::uint8_t {
	Outside,
	WaitingForDecode,
	Pending,
	Ready,
	Failed
};
struct AudioAnalysisBlock {
	static constexpr int width = 32;
	AudioAnalysisStatus status = AudioAnalysisStatus::Outside;
	std::array<std::shared_ptr<float const[]>, width> power;
	std::shared_ptr<AudioWaveformSummaryBlock const> waveform;
	std::exception_ptr error;
};

/// One active display per source. Only the worker touches the sample adapters and transforms.
class AudioAnalysisSession {
	struct Impl;
	std::unique_ptr<Impl> impl;

	public:
	using Ready = std::function<void(uint64_t serial, int first, int count)>;
	AudioAnalysisSession(agi::AudioProvider& provider, uint64_t epoch);
	~AudioAnalysisSession();
	[[nodiscard]] uint64_t Epoch() const;
	/// Each true bit skips a resident bitmap, starting with the one containing view.first.
	/// TryAcquire can request it again after eviction or a style change.
	uint64_t Submit(AudioAnalysisRequest view, Ready ready, std::vector<bool> cached = {});
	void UpdateDecoded(uint64_t epoch, int64_t frames);
	void SetBudget(size_t bytes);
	/// A budget cut can make one bitmap in a coalesced ready range block further work.
	[[nodiscard]] std::optional<int> PendingPresentation(uint64_t serial, int first, int count) const;
	void Presented(uint64_t serial, int first);
	void Detach();
	void Stop();
	[[nodiscard]] AudioAnalysisMetrics Snapshot() const;
	[[nodiscard]] AudioAnalysisBlock TryAcquire(int first, int count, bool consume = true);
};

/// Project's UI-thread owner. Subscribers detach their borrowed provider during notification.
class AudioSourceSession {
	public:
	using Changed = std::function<void(agi::AudioProvider *, agi::fs::path const&)>;

	explicit AudioSourceSession(Changed changed);
	~AudioSourceSession();
	bool Open(std::unique_ptr<agi::AudioProvider> candidate, agi::fs::path const& path);
	void Close();
	[[nodiscard]] agi::AudioProvider *Get() const { return provider.get(); }
	[[nodiscard]] uint64_t Epoch() const { return epoch; }
	[[nodiscard]] AudioAnalysisSession *Analysis() const { return analysis.get(); }

	private:
	Changed changed;
	std::unique_ptr<agi::AudioProvider> provider;
	std::unique_ptr<AudioAnalysisSession> analysis;
	uint64_t epoch = 0;
	bool notifying = false;
	bool close_requested = false;
};
