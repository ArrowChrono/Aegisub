#include "audio_levels.h"

#include "audio_spectrum_levels.h"
#include "include/aegisub/audio_player.h"

#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {
constexpr char level_mode[] = "Audio/Renderer/Spectrum/Level Mode";
constexpr char range_db[] = "Audio/Renderer/Spectrum/Range dB";
constexpr char gain_db[] = "Audio/Renderer/Spectrum/Gain dB";
constexpr char vertical_zoom[] = "Audio/Zoom/Vertical";
constexpr char playback_volume[] = "Audio/Volume";

double cubic_scale(int position) {
	return std::pow(position / 50.0, 3);
}

int legacy_zoom(agi::Options& options) {
	return static_cast<int>(std::clamp<int64_t>(options.Get(vertical_zoom)->GetInt(), 1, 100));
}
}

AudioLevels::AudioLevels(agi::Options& options)
	: options(options), volume(static_cast<int>(std::clamp<int64_t>(options.Get(playback_volume)->GetInt(), 0, 100))) {
	// Older linked profiles only saved changes to the zoom position. Zero
	// denotes an explicit mute, which has no equivalent on the legacy slider.
	if (IsLinked() && volume != 0)
		volume = legacy_zoom(options);

	connections = agi::signal::make_vector({
		options.Get("Audio/Link")->Subscribe(&AudioLevels::Sync, this),
		options.Get("Audio/Spectrum")->Subscribe(&AudioLevels::Sync, this),
		options.Get(level_mode)->Subscribe(&AudioLevels::Sync, this),
		options.Get(gain_db)->Subscribe([this] { changed(); }),
	});
}

bool AudioLevels::IsDbfs() const {
	return dbfs_supported && options.Get("Audio/Spectrum")->GetBool() && options.Get(level_mode)->GetInt() == 1;
}

bool AudioLevels::IsLinked() const {
	return !IsDbfs() && options.Get("Audio/Link")->GetBool();
}

int AudioLevels::RangeDb() const {
	return aegisub::audio_spectrum::NormalizeRangeDb(options.Get(range_db)->GetInt());
}

double AudioLevels::GainDb(int position) {
	return (6 * position - 240) / 10.0;
}

int AudioLevels::VerticalPosition() const {
	if (!IsDbfs())
		return IsLinked() ? std::max(1, volume) : legacy_zoom(options);
	auto const gain = aegisub::audio_spectrum::NormalizeGainDb(options.Get(gain_db)->GetDouble());
	return static_cast<int>(std::lround((gain + 24.0) / 0.6));
}

double AudioLevels::AmplitudeScale() const {
	return cubic_scale(legacy_zoom(options));
}

void AudioLevels::Sync() {
	// Relinking must move the display to the current playback level. Writing
	// the old zoom back to the device would unmute it or cause a volume jump.
	auto *saved = options.Get(playback_volume);
	if (saved->GetInt() != volume) saved->SetInt(volume);
	if (IsLinked()) {
		auto *zoom = options.Get(vertical_zoom);
		int const position = std::max(1, volume);
		if (zoom->GetInt() != position) zoom->SetInt(position);
	}
	changed();
}

void AudioLevels::SetDbfsSupported(bool supported) {
	if (dbfs_supported == supported) return;
	dbfs_supported = supported;
	Sync();
}

void AudioLevels::SelectDbfs(bool enabled) {
	if (dbfs_supported && options.Get("Audio/Spectrum")->GetBool() && enabled != IsDbfs())
		options.Get(level_mode)->SetInt(enabled ? 1 : 0);
}

void AudioLevels::SelectRange(int range) {
	auto *saved = options.Get(range_db);
	if (IsDbfs() && range == aegisub::audio_spectrum::NormalizeRangeDb(range) && range != saved->GetInt())
		saved->SetInt(range);
}

void AudioLevels::ToggleLink() {
	if (!IsDbfs()) options.Get("Audio/Link")->SetBool(!IsLinked());
}

void AudioLevels::OnPlayerOpened(AudioPlayer& player) {
	player.SetVolume(cubic_scale(volume));
	Sync();
}

void AudioLevels::ChangeVolume(int position, AudioPlayer *player) {
	if (position != volume && player)
		player->SetVolume(cubic_scale(position));
	volume = position;
	Sync();
}

void AudioLevels::SetVerticalPosition(int position, AudioPlayer *player) {
	if (IsDbfs()) {
		auto *gain = options.Get(gain_db);
		double const value = GainDb(std::clamp(position, 0, 100));
		if (gain->GetDouble() != value) gain->SetDouble(value);
		return;
	}
	position = std::clamp(position, 1, 100);
	if (!IsLinked())
		options.Get(vertical_zoom)->SetInt(position);
	else if (position != VerticalPosition()) {
		// A wheel or scroll-end event at the lower stop must not lift a mute.
		ChangeVolume(position, player);
		return;
	}
	changed();
}

void AudioLevels::StepVertical(int steps, AudioPlayer *player) {
	if (steps) SetVerticalPosition(VerticalPosition() + 3 * steps, player);
}

void AudioLevels::SetVolumePosition(int position, AudioPlayer *player) {
	if (!IsLinked()) ChangeVolume(std::clamp(position, 0, 100), player);
}
