#pragma once

#include "audio_provider_factory.h"

#include <libaegisub/audio/provider.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace aegisub::gacui::smoke {

inline double ValidateUncachedRanges(
	agi::fs::path const& path, std::string const& preferred_provider,
	agi::BackgroundRunner *runner, std::shared_ptr<agi::SingleChoiceInteractionSink> choices,
	int sample_rate, std::int64_t total_samples,
	std::vector<std::pair<std::int64_t, std::vector<std::int16_t>>> const& ranges,
	double max_normalized_rms_error) {
	auto require = [](bool condition, std::string const& reason) {
		if (!condition)
			throw std::runtime_error(reason);
	};
	require(std::isfinite(max_normalized_rms_error) && max_normalized_rms_error >= 0 && max_normalized_rms_error < 1, "Uncached PCM requires a fixed, discriminating error bound");
	require(ranges.size() >= 3, "Uncached PCM requires nonmonotone reference ranges");
	bool forward = false, backward = false;
	for (std::size_t index = 1; index < ranges.size(); ++index) {
		forward |= ranges[index].first > ranges[index - 1].first;
		backward |= ranges[index].first < ranges[index - 1].first;
	}
	require(forward && backward, "Uncached PCM ranges must seek both forward and backward");

	auto provider = GetAudioProviderWithPreferred(path, preferred_provider, runner, std::move(choices));
	auto const selection = GetLastAudioProviderSelectionReport();
	require(provider && selection.selected_provider == preferred_provider,
			"Uncached PCM did not open the requested real provider: " + preferred_provider);
	auto const stats = provider->GetMemoryStats();
	require(stats.provider_name == preferred_provider && stats.storage_kind.empty(),
			"Uncached PCM unexpectedly used a cache or a different provider");
	auto const format = preferred_provider + " channels=" + std::to_string(provider->GetChannels()) + " bytes_per_sample=" + std::to_string(provider->GetBytesPerSample()) + " float=" + std::to_string(provider->AreSamplesFloat()) + " rate=" + std::to_string(provider->GetSampleRate()) + " total_samples=" + std::to_string(provider->GetNumSamples());
	bool const signed16 = provider->GetBytesPerSample() == 2 && !provider->AreSamplesFloat();
	bool const float32 = provider->GetBytesPerSample() == 4 && provider->AreSamplesFloat();
	require(provider->GetChannels() == 1 && (signed16 || float32),
			"Uncached PCM fixture has an unexpected native sample format: " + format);
	if (provider->GetSampleRate() != sample_rate || provider->GetNumSamples() != total_samples) {
		auto const basename = std::filesystem::path(preferred_provider).filename().string() + "-" + path.stem().string();
		std::ofstream details(basename + ".txt");
		details << format << "\nexpected_rate=" << sample_rate << " expected_total_samples=" << total_samples << '\n';
		auto const count = provider->GetNumSamples();
		if (count > 0 && count <= 200000) {
			try {
				std::vector<std::int16_t> actual(static_cast<std::size_t>(count), std::numeric_limits<std::int16_t>::min());
				provider->GetInt16MonoAudioChecked(actual.data(), 0, count);
				auto const first = std::ranges::find_if(actual, [](auto sample) { return sample != 0; });
				details << "first_nonzero=" << (first == actual.end() ? -1 : std::distance(actual.begin(), first))
						<< " converted_sample_count=" << actual.size() << '\n';
				std::ofstream pcm(basename + ".s16", std::ios::binary);
				pcm.write(reinterpret_cast<char const *>(actual.data()), static_cast<std::streamsize>(actual.size() * sizeof(std::int16_t)));
				details << "pcm_written=" << static_cast<bool>(pcm) << '\n';
			}
			catch (agi::Exception const& error) {
				details << "diagnostic_decode_error=" << error.GetMessage() << '\n';
			}
			catch (std::exception const& error) {
				details << "diagnostic_decode_error=" << error.what() << '\n';
			}
			catch (...) {
				details << "diagnostic_decode_error=unexpected exception\n";
			}
		}
		else
			details << "diagnostic_decode_skipped=source outside 1..200000 sample bound\n";
		require(false, "Uncached PCM sample rate or source duration differs from the fixture contract: " + format);
	}

	double worst_error = 0;
	constexpr auto sentinel = std::numeric_limits<std::int16_t>::min();
	for (auto const& [start, expected] : ranges) {
		auto const context = format + " uncached PCM at sample " + std::to_string(start);
		require(!expected.empty(), context + ": empty reference range");
		require(std::ranges::find(expected, sentinel) == expected.end(),
				context + ": fixture overlaps the unwritten-sample sentinel");
		std::vector<std::int16_t> actual(expected.size(), sentinel);
		provider->GetInt16MonoAudioChecked(actual.data(), start, static_cast<std::int64_t>(actual.size()));
		require(std::ranges::find(actual, sentinel) == actual.end(), context + ": decoder left unwritten samples");
		double reference_energy = 0, error_energy = 0;
		for (std::size_t index = 0; index < expected.size(); ++index) {
			auto const position = start + static_cast<std::int64_t>(index);
			if (position < 0 || position >= total_samples) {
				require(expected[index] == 0, context + ": reference has nonzero out-of-source padding");
				require(actual[index] == 0, context + ": decoder has nonzero out-of-source padding");
			}
			auto const reference = static_cast<double>(expected[index]);
			auto const difference = static_cast<double>(actual[index]) - reference;
			auto const residual = std::max(0.0, std::abs(difference) - 2.0);
			reference_energy += reference * reference;
			error_energy += residual * residual;
		}
		if (reference_energy == 0) {
			require(std::ranges::all_of(actual, [](auto sample) { return sample == 0; }),
					context + ": decoder replaced reference silence with nonzero PCM");
			continue;
		}
		auto const normalized_error = std::sqrt(error_energy / reference_energy);
		worst_error = std::max(worst_error, normalized_error);
		require(normalized_error <= max_normalized_rms_error,
				context + ": normalized RMS error " + std::to_string(normalized_error) + " exceeds fixed bound " + std::to_string(max_normalized_rms_error));
	}
	return worst_error;
}

} // namespace aegisub::gacui::smoke
