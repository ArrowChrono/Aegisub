#pragma once

#include "audio_session.h"

#include <GacUI.h>

#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace aegisub::gacui {

class AudioWaveform;
class AudioSkiaView;

// Configured selects the opt-in Skia build when available. Legacy keeps the
// earlier mono view available for explicit comparison and OFF-build acceptance.
enum class AudioDisplayBackend { Configured,
								 Legacy };

enum class AudioAction { Open,
						 PlayLine,
						 Stop,
						 Close,
						 CancelOpen,
						 ChooseTrack,
						 ZoomIn,
						 ZoomOut,
						 FitLine,
						 PlaySelection,
						 PanLeft,
						 PanRight,
						 ToggleSpectrum };

// The native window owns the controls. Join audio work before destroying it or
// shutting down AppRuntime; the session never uses the UI thread for playback.
class AudioWindow {
	vl::presentation::controls::GuiControl& container;
	bool compact_layout;
	std::shared_ptr<agi::FileDialogService> files;
	std::function<void(std::exception_ptr)> report_error;
	std::unique_ptr<AudioSession> session;
	std::unique_ptr<AudioWaveform> waveform;
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	std::unique_ptr<AudioSkiaView> skia_view;
#endif
	std::vector<std::function<void()>> disconnect;
	std::array<vl::presentation::controls::GuiButton *, 13> buttons{};
	vl::presentation::controls::GuiComboBoxListControl *providers = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *tracks = nullptr;
	vl::presentation::controls::GuiTextList *track_items = nullptr;
	vl::presentation::controls::GuiScroll *volume = nullptr;
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiLabel *activity = nullptr;
	std::vector<std::string> provider_names;
	std::function<void(std::optional<int>)> choice_reply;
	std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> line_range;
	std::function<void()> before_command;
	std::function<void()> on_state_changed;
	std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> timing_range;
	std::function<bool(std::int64_t, std::int64_t)> stage_timing;
	std::uint64_t waveform_source = 0;
	std::string waveform_view_error;
	bool updating_volume = false;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void RunAction(std::function<void()> const& action);
	void Refresh(AudioSessionSnapshot const& state);
	void RequestWaveform(std::int64_t start_ms, std::int64_t end_ms, int width);
	void RefreshWaveform(AudioWaveformDataSnapshot const& state);
	void RefreshContent(AudioContentDataSnapshot const& state);
	void RefreshSkiaView();
	void DismissChoice();
	void RequestChoice(agi::SingleChoiceInteractionRequest const& request,
					   std::function<void(std::optional<int>)> reply);

	public:
	AudioWindow(vl::presentation::controls::GuiWindow& window,
				std::shared_ptr<agi::FileDialogService> files,
				std::function<void(std::exception_ptr)> report_error,
				vl::presentation::controls::GuiControl *container = nullptr,
				AudioSessionSourceFactory source_factory = {}, AudioSessionPlayerFactory player_factory = {},
				AudioDisplayBackend backend = AudioDisplayBackend::Configured, bool compact_layout = false);
	~AudioWindow();
	AudioWindow(AudioWindow const&) = delete;
	AudioWindow& operator=(AudioWindow const&) = delete;

	void Open();
	void Close();
	void CancelOpen();
	void PlayLine();
	void Stop();
	void PlaySelection();
	void ZoomWaveform(double factor);
	void PanWaveform(int direction);
	void FitTimingRange();
	void SetSpectrum(bool spectrum);
	[[nodiscard]] bool IsSpectrum() const;
	[[nodiscard]] bool UsesSkiaAudio() const;
	[[nodiscard]] AudioSkiaView *SkiaView() const;
	void SetTimingCallbacks(std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> range,
							std::function<bool(std::int64_t, std::int64_t)> stage);
	void RefreshTimingRange();
	std::uint64_t PlayRangeForVideo(int start_ms, int end_ms);
	void StopForVideo();
	void SetBeforeCommandCallback(std::function<void()> callback);
	void SetStateChangedCallback(std::function<void()> callback);
	void SetRangeCallback(std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> callback);
	void RefreshRangeState();
	[[nodiscard]] AudioSessionSnapshot const& Snapshot() const;
	[[nodiscard]] AudioWaveformDataSnapshot const& WaveformData() const;
	[[nodiscard]] AudioContentDataSnapshot const& ContentData() const;
	[[nodiscard]] AudioWaveform& Waveform() const { return *waveform; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(AudioAction action) const {
		return buttons.at(static_cast<std::size_t>(action));
	}
	[[nodiscard]] vl::presentation::controls::GuiScroll *GetVolumeBar() const { return volume; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetProviderChoice() const { return providers; }
};

}
