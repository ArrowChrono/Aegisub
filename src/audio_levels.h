#pragma once

#include <libaegisub/signal.h>

#include <vector>

namespace agi {
class Options;
}
class AudioPlayer;

/// Playback volume outlives the audio panel and individual output devices.
class AudioLevels final {
	agi::Options& options;
	bool dbfs_supported = true;
	int volume;
	agi::signal::Signal<> changed;
	std::vector<agi::signal::Connection> connections;

	void Sync();
	void ChangeVolume(int position, AudioPlayer *player);

	public:
	explicit AudioLevels(agi::Options& options);
	[[nodiscard]] bool DbfsSupported() const { return dbfs_supported; }
	[[nodiscard]] bool IsDbfs() const;
	[[nodiscard]] bool IsLinked() const;
	[[nodiscard]] int RangeDb() const;
	[[nodiscard]] int VerticalPosition() const;
	[[nodiscard]] int VolumePosition() const { return volume; }
	[[nodiscard]] double AmplitudeScale() const;
	[[nodiscard]] static double GainDb(int position);

	void SetDbfsSupported(bool supported);
	void SelectDbfs(bool enabled);
	void SelectRange(int range);
	void ToggleLink();
	void OnPlayerOpened(AudioPlayer& player);
	void SetVerticalPosition(int position, AudioPlayer *player);
	void StepVertical(int steps, AudioPlayer *player);
	void SetVolumePosition(int position, AudioPlayer *player);

	DEFINE_SIGNAL_ADDERS(changed, AddChangeListener)
};
