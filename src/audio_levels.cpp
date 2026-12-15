#include "audio_levels.h"

#include "include/aegisub/audio_player.h"

#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {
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
	});
}

bool AudioLevels::IsLinked() const {
	return options.Get("Audio/Link")->GetBool();
}

int AudioLevels::VerticalPosition() const {
	return IsLinked() ? std::max(1, volume) : legacy_zoom(options);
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

void AudioLevels::ToggleLink() {
	options.Get("Audio/Link")->SetBool(!IsLinked());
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
